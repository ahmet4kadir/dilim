// Reading the registry. Nothing in here writes.
#pragma once
#include "../core/common.h"

namespace dilim {

struct Key {
    HKEY h = nullptr;
    Key(HKEY parent, const wchar_t* path, REGSAM view = 0) {
        if (RegOpenKeyExW(parent, path, 0, KEY_READ | view, &h) != ERROR_SUCCESS) h = nullptr;
    }
    ~Key() {
        if (h) RegCloseKey(h);
    }
    Key(const Key&) = delete;
    Key& operator=(const Key&) = delete;
    explicit operator bool() const { return h != nullptr; }

    std::wstring string(const wchar_t* name) const {
        wchar_t buf[2048];
        DWORD size = sizeof buf;
        if (RegGetValueW(h, nullptr, name, RRF_RT_REG_SZ, nullptr, buf, &size) != ERROR_SUCCESS) return {};
        return buf;
    }
    DWORD number(const wchar_t* name) const {
        DWORD v = 0, size = sizeof v;
        return RegGetValueW(h, nullptr, name, RRF_RT_REG_DWORD, nullptr, &v, &size) == ERROR_SUCCESS ? v : 0;
    }
    std::vector<std::wstring> subkeys() const {
        std::vector<std::wstring> out;
        wchar_t name[256];
        for (DWORD i = 0;; ++i) {
            DWORD n = 256;
            if (RegEnumKeyExW(h, i, name, &n, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) return out;
            out.emplace_back(name, n);
        }
    }
    template <typename F>  // F(name, type, bytes)
    void values(F&& f) const {
        std::vector<wchar_t> name(16384);
        std::vector<uint8_t> data(4096);
        for (DWORD i = 0;; ++i) {
            DWORD n = static_cast<DWORD>(name.size()), size = static_cast<DWORD>(data.size()), type = 0;
            const LSTATUS st = RegEnumValueW(h, i, name.data(), &n, nullptr, &type, data.data(), &size);
            if (st == ERROR_MORE_DATA) continue;
            if (st != ERROR_SUCCESS) return;
            f(std::wstring(name.data(), n), type, std::span<const uint8_t>(data.data(), size));
        }
    }
    template <typename F>  // F(name, bytes)
    void binaryValues(F&& f) const {
        values([&](std::wstring name, DWORD type, std::span<const uint8_t> data) {
            if (type == REG_BINARY) f(std::move(name), data);
        });
    }
    template <typename F>  // F(name, text), with %VARIABLES% as they are
    void textValues(F&& f) const {
        values([&](std::wstring name, DWORD type, std::span<const uint8_t> data) {
            if (type != REG_SZ && type != REG_EXPAND_SZ) return;
            std::wstring text(data.size() / 2, L'\0');
            std::memcpy(text.data(), data.data(), text.size() * 2);
            f(std::move(name), text.substr(0, text.find(L'\0')));
        });
    }
};

}  // namespace dilim
