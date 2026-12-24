#include "../core/common.h"

#include <objbase.h>
#include <initguid.h>
#include <devpkey.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <wuapi.h>
#include <wrl/client.h>

#include "drivers.h"

#include "../core/text.h"

namespace dilim {
namespace {
using Microsoft::WRL::ComPtr;

struct Bstr {
    BSTR s = nullptr;
    Bstr() = default;
    explicit Bstr(const wchar_t* t) : s(SysAllocString(t)) {}
    ~Bstr() { SysFreeString(s); }
    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;
    std::wstring str() const { return s ? std::wstring(s, SysStringLen(s)) : std::wstring(); }
};

// Windows Update insists on a callback object, even when we only poll.
class Done : public ISearchCompletedCallback {
public:
    STDMETHODIMP QueryInterface(REFIID id, void** out) override {
        if (id != __uuidof(IUnknown) && id != __uuidof(ISearchCompletedCallback)) return *out = nullptr, E_NOINTERFACE;
        *out = static_cast<ISearchCompletedCallback*>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++count_; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG n = --count_;
        if (!n) delete this;
        return n;
    }
    STDMETHODIMP Invoke(ISearchJob*, ISearchCompletedCallbackArgs*) override { return S_OK; }
    virtual ~Done() = default;

private:
    std::atomic<ULONG> count_ = 1;
};
}  // namespace

std::vector<DriverInfo> listDrivers() {
    std::vector<DriverInfo> out;
    const HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return out;
    SP_DEVINFO_DATA dev{sizeof dev};
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); ++i) {
        const auto text = [&](const DEVPROPKEY& key) {
            wchar_t buf[512];
            DEVPROPTYPE type = 0;
            return SetupDiGetDevicePropertyW(set, &dev, &key, &type, reinterpret_cast<PBYTE>(buf), sizeof buf, nullptr, 0) && type == DEVPROP_TYPE_STRING ? std::wstring(buf) : std::wstring();
        };
        DriverInfo d;
        d.device = text(DEVPKEY_Device_FriendlyName);
        if (d.device.empty()) d.device = text(DEVPKEY_Device_DeviceDesc);
        if (d.device.empty()) d.device = text(DEVPKEY_Device_InstanceId);
        d.kind = text(DEVPKEY_Device_Class);
        d.provider = text(DEVPKEY_Device_DriverProvider);
        d.version = text(DEVPKEY_Device_DriverVersion);
        FILETIME date{};
        DEVPROPTYPE type = 0;
        if (SetupDiGetDevicePropertyW(set, &dev, &DEVPKEY_Device_DriverDate, &type, reinterpret_cast<PBYTE>(&date), sizeof date, nullptr, 0) && type == DEVPROP_TYPE_FILETIME)
            d.date = unixFromFiletime((int64_t(date.dwHighDateTime) << 32) | date.dwLowDateTime);
        ULONG status = 0, problem = 0;
        if (CM_Get_DevNode_Status(&status, &problem, dev.DevInst, 0) == CR_SUCCESS && (status & DN_HAS_PROBLEM)) d.problem = problem;
        if (d.version.empty() && !d.problem) continue;  // volumes, software components
        out.push_back(std::move(d));
    }
    SetupDiDestroyDeviceInfoList(set);
    return tidyDrivers(std::move(out));
}

void findDriverUpdates(UpdateSearch& s) {
    ComPtr<IUpdateSession> session;
    ComPtr<IUpdateSearcher> searcher;
    ComPtr<ISearchJob> job;
    ComPtr<ISearchResult> result;
    ComPtr<IUpdateCollection> updates;
    const auto ok = [&](HRESULT hr) { return SUCCEEDED(s.error = hr); };
    const Bstr client(L"Dilim"), criteria(L"IsInstalled=0 and Type='Driver' and IsHidden=0");
    ComPtr<Done> done;
    done.Attach(new Done);
    VARIANT state;
    VariantInit(&state);
    if (!ok(CoCreateInstance(__uuidof(UpdateSession), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&session))) || !ok(session->put_ClientApplicationID(client.s)) ||
        !ok(session->CreateUpdateSearcher(&searcher)) || !ok(searcher->BeginSearch(criteria.s, done.Get(), state, &job)))
        return;
    for (VARIANT_BOOL finished = VARIANT_FALSE; !finished;) {
        if (s.cancel) job->RequestAbort();
        if (!ok(job->get_IsCompleted(&finished))) return;
        if (!finished) Sleep(150);
    }
    const HRESULT end = searcher->EndSearch(job.Get(), &result);
    job->CleanUp();
    LONG count = 0;
    if (!ok(end) || !ok(result->get_Updates(&updates)) || !ok(updates->get_Count(&count))) return;
    for (LONG i = 0; i < count; ++i) {
        ComPtr<IUpdate> u;
        if (FAILED(updates->get_Item(i, &u))) continue;
        DriverUpdate d;
        Bstr title, provider;
        if (SUCCEEDED(u->get_Title(&title.s))) d.title = title.str();
        ComPtr<IWindowsDriverUpdate> driver;
        if (SUCCEEDED(u.As(&driver))) {
            if (SUCCEEDED(driver->get_DriverProvider(&provider.s))) d.provider = provider.str();
            DATE date = 0;  // days since 1899-12-30
            if (SUCCEEDED(driver->get_DriverVerDate(&date)) && date > 25569) d.date = uint32_t((date - 25569) * 86400);
        }
        s.found.push_back(std::move(d));
    }
}

}  // namespace dilim
