#include "fileinfo.h"

namespace dilim {

std::wstring versionText(const std::wstring& path, const wchar_t* field) {
    DWORD ignored = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!size || size > (1u << 20)) return {};
    std::vector<uint8_t> data(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data())) return {};
    struct Lang {
        WORD language, codepage;
    }* lang = nullptr;
    UINT n = 0;
    if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&lang), &n) || n < sizeof *lang) return {};
    wchar_t key[96];
    swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\%ls", lang->language, lang->codepage, field);
    wchar_t* text = nullptr;
    if (!VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &n) || !text || n < 2) return {};
    std::wstring s(text, wcsnlen(text, n));
    while (!s.empty() && s.back() == L' ') s.pop_back();
    return s.size() > 80 ? std::wstring() : s;
}

}  // namespace dilim
