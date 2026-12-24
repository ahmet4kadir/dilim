#include "accessible.h"

#include <ole2.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>

namespace dilim {

using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

struct Accessible::Shared {
    HWND window = nullptr;  // null once the window is gone
    std::function<void(Id)> act;
    std::function<void(Id, std::wstring)> write;
    std::vector<Element> elements;
    Id focus = 0;
    ComPtr<IRawElementProviderFragmentRoot> root;

    const Element* find(Id id) const {
        const auto it = std::find_if(elements.begin(), elements.end(), [id](const auto& e) { return e.id == id; });
        return it == elements.end() ? nullptr : &*it;
    }
    UiaRect onScreen(RectF r) const {
        const double s = GetDpiForWindow(window) / 96.0;
        POINT p{0, 0};
        ClientToScreen(window, &p);
        return {p.x + r.x * s, p.y + r.y * s, r.w * s, r.h * s};
    }
};

namespace {

using Shared = std::shared_ptr<Accessible::Shared>;
constexpr auto kOptions = static_cast<ProviderOptions>(ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading);

ComPtr<IRawElementProviderFragment> makeItem(const Shared& s, Id id);

class Item : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple, IRawElementProviderFragment, IInvokeProvider, IToggleProvider, ISelectionItemProvider, IValueProvider> {
public:
    Item(Shared s, Id id) : s_(std::move(s)), id_(id) {}

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* r) override { return *r = kOptions, S_OK; }
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** r) override { return *r = nullptr, S_OK; }
    IFACEMETHODIMP GetPatternProvider(PATTERNID pattern, IUnknown** r) override {
        *r = nullptr;
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        const bool fits = (pattern == UIA_InvokePatternId && e->role == Role::Button) || (pattern == UIA_TogglePatternId && e->role == Role::CheckBox) ||
                          (pattern == UIA_SelectionItemPatternId && (e->role == Role::Radio || e->role == Role::Tab)) || (pattern == UIA_ValuePatternId && e->role == Role::Edit);
        if (!fits) return S_OK;
        if (pattern == UIA_InvokePatternId) *r = static_cast<IInvokeProvider*>(this);
        else if (pattern == UIA_TogglePatternId) *r = static_cast<IToggleProvider*>(this);
        else if (pattern == UIA_SelectionItemPatternId) *r = static_cast<ISelectionItemProvider*>(this);
        else *r = static_cast<IValueProvider*>(this);
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID property, VARIANT* r) override {
        VariantInit(r);
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto number = [&](LONG v) { r->vt = VT_I4, r->lVal = v; };
        const auto yes = [&](bool v) { r->vt = VT_BOOL, r->boolVal = v ? VARIANT_TRUE : VARIANT_FALSE; };
        const auto text = [&](const std::wstring& v) { r->vt = VT_BSTR, r->bstrVal = SysAllocStringLen(v.data(), UINT(v.size())); };
        switch (property) {
        case UIA_ControlTypePropertyId: {
            constexpr CONTROLTYPEID types[] = {UIA_ButtonControlTypeId, UIA_CheckBoxControlTypeId, UIA_RadioButtonControlTypeId, UIA_TabItemControlTypeId, UIA_EditControlTypeId, UIA_TextControlTypeId};
            number(types[int(e->role)]);
            break;
        }
        case UIA_NamePropertyId: text(e->name); break;
        case UIA_AutomationIdPropertyId: text(std::to_wstring(e->id)); break;
        case UIA_IsEnabledPropertyId: yes(e->usable); break;
        case UIA_IsKeyboardFocusablePropertyId: yes(e->focusable && e->usable); break;
        case UIA_HasKeyboardFocusPropertyId: yes(s_->focus == e->id); break;
        }
        return S_OK;
    }

    IFACEMETHODIMP Navigate(NavigateDirection to, IRawElementProviderFragment** r) override {
        *r = nullptr;
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        const auto& all = s_->elements;
        const size_t i = size_t(e - all.data());
        if (to == NavigateDirection_Parent) return s_->root.CopyTo(IID_PPV_ARGS(r));
        if (to == NavigateDirection_NextSibling && i + 1 < all.size()) *r = makeItem(s_, all[i + 1].id).Detach();
        if (to == NavigateDirection_PreviousSibling && i > 0) *r = makeItem(s_, all[i - 1].id).Detach();
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** r) override {
        const int id[] = {UiaAppendRuntimeId, int(id_)};
        *r = SafeArrayCreateVector(VT_I4, 0, 2);
        for (LONG i = 0; *r && i < 2; ++i) SafeArrayPutElement(*r, &i, const_cast<int*>(&id[i]));
        return *r ? S_OK : E_OUTOFMEMORY;
    }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* r) override {
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        return *r = s_->onScreen(e->rect), S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** r) override { return *r = nullptr, S_OK; }
    IFACEMETHODIMP SetFocus() override { return S_OK; }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** r) override { return s_->root.CopyTo(r); }

    IFACEMETHODIMP Invoke() override {
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        if (!e->usable) return UIA_E_ELEMENTNOTENABLED;
        s_->act(id_);
        return S_OK;
    }
    IFACEMETHODIMP Toggle() override { return Invoke(); }
    IFACEMETHODIMP get_ToggleState(ToggleState* r) override {
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        return *r = e->on ? ToggleState_On : ToggleState_Off, S_OK;
    }
    IFACEMETHODIMP Select() override { return Invoke(); }
    IFACEMETHODIMP AddToSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP RemoveFromSelection() override { return UIA_E_INVALIDOPERATION; }
    IFACEMETHODIMP get_IsSelected(BOOL* r) override {
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        return *r = e->on, S_OK;
    }
    IFACEMETHODIMP get_SelectionContainer(IRawElementProviderSimple** r) override { return *r = nullptr, S_OK; }
    IFACEMETHODIMP SetValue(LPCWSTR v) override {
        if (!me()) return UIA_E_ELEMENTNOTAVAILABLE;
        s_->write(id_, v ? v : L"");
        return S_OK;
    }
    IFACEMETHODIMP get_Value(BSTR* r) override {
        const Element* e = me();
        if (!e) return UIA_E_ELEMENTNOTAVAILABLE;
        *r = SysAllocStringLen(e->value.data(), UINT(e->value.size()));
        return *r ? S_OK : E_OUTOFMEMORY;
    }
    IFACEMETHODIMP get_IsReadOnly(BOOL* r) override { return *r = FALSE, S_OK; }

private:
    const Element* me() const { return s_->window ? s_->find(id_) : nullptr; }
    const Shared s_;
    const Id id_;
};

ComPtr<IRawElementProviderFragment> makeItem(const Shared& s, Id id) {
    ComPtr<IRawElementProviderFragment> r;
    Make<Item>(s, id).As(&r);
    return r;
}

class Root : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IRawElementProviderSimple, IRawElementProviderFragment, IRawElementProviderFragmentRoot> {
public:
    explicit Root(std::weak_ptr<Accessible::Shared> s) : s_(std::move(s)) {}

    IFACEMETHODIMP get_ProviderOptions(ProviderOptions* r) override { return *r = kOptions, S_OK; }
    IFACEMETHODIMP GetPatternProvider(PATTERNID, IUnknown** r) override { return *r = nullptr, S_OK; }
    IFACEMETHODIMP GetPropertyValue(PROPERTYID, VARIANT* r) override { return VariantInit(r), S_OK; }  // the window answers
    IFACEMETHODIMP get_HostRawElementProvider(IRawElementProviderSimple** r) override {
        *r = nullptr;
        const auto s = s_.lock();
        return s && s->window ? UiaHostProviderFromHwnd(s->window, r) : UIA_E_ELEMENTNOTAVAILABLE;
    }
    IFACEMETHODIMP Navigate(NavigateDirection to, IRawElementProviderFragment** r) override {
        *r = nullptr;
        const auto s = s_.lock();
        if (!s || s->elements.empty()) return S_OK;
        if (to == NavigateDirection_FirstChild) *r = makeItem(s, s->elements.front().id).Detach();
        if (to == NavigateDirection_LastChild) *r = makeItem(s, s->elements.back().id).Detach();
        return S_OK;
    }
    IFACEMETHODIMP GetRuntimeId(SAFEARRAY** r) override { return *r = nullptr, S_OK; }
    IFACEMETHODIMP get_BoundingRectangle(UiaRect* r) override {
        const auto s = s_.lock();
        if (!s || !s->window) return UIA_E_ELEMENTNOTAVAILABLE;
        RECT c;
        GetClientRect(s->window, &c);
        POINT p{0, 0};
        ClientToScreen(s->window, &p);
        *r = {double(p.x), double(p.y), double(c.right), double(c.bottom)};
        return S_OK;
    }
    IFACEMETHODIMP GetEmbeddedFragmentRoots(SAFEARRAY** r) override { return *r = nullptr, S_OK; }
    IFACEMETHODIMP SetFocus() override { return S_OK; }
    IFACEMETHODIMP get_FragmentRoot(IRawElementProviderFragmentRoot** r) override {
        *r = this;
        AddRef();
        return S_OK;
    }
    IFACEMETHODIMP ElementProviderFromPoint(double x, double y, IRawElementProviderFragment** r) override {
        *r = nullptr;
        const auto s = s_.lock();
        if (!s || !s->window) return S_OK;
        const Element* best = nullptr;  // the smallest one there
        for (const auto& e : s->elements) {
            const UiaRect b = s->onScreen(e.rect);
            if (x < b.left || y < b.top || x >= b.left + b.width || y >= b.top + b.height) continue;
            if (!best || e.rect.w * e.rect.h < best->rect.w * best->rect.h) best = &e;
        }
        if (best) *r = makeItem(s, best->id).Detach();
        return S_OK;
    }
    IFACEMETHODIMP GetFocus(IRawElementProviderFragment** r) override {
        *r = nullptr;
        const auto s = s_.lock();
        if (s && s->find(s->focus)) *r = makeItem(s, s->focus).Detach();
        return S_OK;
    }

private:
    const std::weak_ptr<Accessible::Shared> s_;  // Shared owns the root
};

}  // namespace

Accessible::Accessible(HWND window, std::function<void(Id)> act, std::function<void(Id, std::wstring)> write) : shared_(std::make_shared<Shared>()) {
    shared_->window = window;
    shared_->act = std::move(act);
    shared_->write = std::move(write);
    Make<Root>(shared_).As(&shared_->root);
}
Accessible::~Accessible() {
    ComPtr<IRawElementProviderSimple> simple;
    shared_->root.As(&simple);
    UiaReturnRawElementProvider(shared_->window, 0, 0, nullptr);
    shared_->window = nullptr;
    shared_->root.Reset();
    if (simple) UiaDisconnectProvider(simple.Get());
}

LRESULT Accessible::answer(WPARAM w, LPARAM l) {
    ComPtr<IRawElementProviderSimple> simple;
    shared_->root.As(&simple);
    return UiaReturnRawElementProvider(shared_->window, w, l, simple.Get());
}

void Accessible::update(const std::vector<Element>& elements, Id focus) {
    auto& s = *shared_;
    const bool same = std::equal(elements.begin(), elements.end(), s.elements.begin(), s.elements.end(), [](const auto& a, const auto& b) { return a.id == b.id; });
    const bool moved = focus != s.focus;
    s.elements = elements;
    s.focus = focus;
    if (!UiaClientsAreListening()) return;
    if (!same) {
        ComPtr<IRawElementProviderSimple> root;
        s.root.As(&root);
        int id[] = {UiaAppendRuntimeId, 0};
        UiaRaiseStructureChangedEvent(root.Get(), StructureChangeType_ChildrenInvalidated, id, 2);
    }
    if (moved && s.find(focus)) {
        ComPtr<IRawElementProviderSimple> item;
        makeItem(shared_, focus).As(&item);
        UiaRaiseAutomationEvent(item.Get(), UIA_AutomationFocusChangedEventId);
    }
}

}  // namespace dilim
