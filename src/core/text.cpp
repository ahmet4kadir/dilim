#include "text.h"

#include <cwchar>

namespace dilim {
namespace {
bool g_comma = false;
}

void setDecimalComma(bool comma) { g_comma = comma; }

void appendWtf8(std::string& out, std::wstring_view in) {
    for (size_t i = 0; i < in.size(); ++i) {
        uint32_t c = in[i];
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
            continue;
        }
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < in.size() && in[i + 1] >= 0xDC00 && in[i + 1] < 0xE000)
            c = 0x10000 + ((c - 0xD800) << 10) + (in[++i] - 0xDC00);
        if (c < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (c >> 6)));
        } else {
            if (c < 0x10000) {
                out.push_back(static_cast<char>(0xE0 | (c >> 12)));
            } else {
                out.push_back(static_cast<char>(0xF0 | (c >> 18)));
                out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
            }
            out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        }
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

void appendWide(std::wstring& out, std::string_view in) {
    for (size_t i = 0; i < in.size();) {
        const uint8_t b = static_cast<uint8_t>(in[i]);
        const int extra = b < 0x80 ? 0 : b < 0xE0 ? 1 : b < 0xF0 ? 2 : 3;
        if (i + extra >= in.size() && extra) return;  // truncated input
        uint32_t c = extra == 0 ? b : b & (0x3F >> extra);
        for (int k = 1; k <= extra; ++k) c = (c << 6) | (static_cast<uint8_t>(in[i + k]) & 0x3F);
        i += extra + 1;
        if (c >= 0x10000) {
            c -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (c >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (c & 0x3FF)));
        } else {
            out.push_back(static_cast<wchar_t>(c));
        }
    }
}

std::string toWtf8(std::wstring_view in) {
    std::string s;
    s.reserve(in.size());
    appendWtf8(s, in);
    return s;
}
std::wstring toWide(std::string_view in) {
    std::wstring s;
    s.reserve(in.size());
    appendWide(s, in);
    return s;
}

wchar_t foldChar(wchar_t c) {
    if (c < 0x80) return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + 32) : c;
    // CharUpperW on a single character is the same simple mapping NTFS uses.
    return static_cast<wchar_t>(reinterpret_cast<uintptr_t>(CharUpperW(reinterpret_cast<LPWSTR>(static_cast<uintptr_t>(c)))));
}
wchar_t foldSearchChar(wchar_t c) {
    if (c == 0x130 || c == 0x131) return L'i';
    return foldChar(c);
}
std::wstring fold(std::wstring_view s) {
    std::wstring r(s);
    for (auto& c : r) c = foldChar(c);
    return r;
}
std::wstring foldSearch(std::wstring_view s) {
    std::wstring r(s);
    for (auto& c : r) c = foldSearchChar(c);
    return r;
}
bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && startsWithIgnoreCase(a, b);
}
bool startsWithIgnoreCase(std::wstring_view s, std::wstring_view p) {
    if (s.size() < p.size()) return false;
    for (size_t i = 0; i < p.size(); ++i)
        if (s[i] != p[i] && foldChar(s[i]) != foldChar(p[i])) return false;
    return true;
}
bool endsWithIgnoreCase(std::wstring_view s, std::wstring_view x) {
    return s.size() >= x.size() && equalsIgnoreCase(s.substr(s.size() - x.size()), x);
}

bool isSameOrUnder(std::wstring_view path, std::wstring_view dir) {
    while (!dir.empty() && dir.back() == L'\\') dir.remove_suffix(1);
    if (dir.empty() || !startsWithIgnoreCase(path, dir)) return false;
    return path.size() == dir.size() || path[dir.size()] == L'\\';
}
std::wstring elidePath(std::wstring_view path, const std::function<bool(std::wstring_view)>& fits) {
    if (fits(path)) return std::wstring(path);
    const size_t root = path.find(L'\\');
    if (root != std::wstring_view::npos) {
        const std::wstring head = std::wstring(path.substr(0, root + 1)) + L"\x2026";
        for (size_t at = path.find(L'\\', root + 1); at != std::wstring_view::npos; at = path.find(L'\\', at + 1))
            if (auto s = head + std::wstring(path.substr(at)); fits(s)) return s;
        path.remove_prefix(path.rfind(L'\\') + 1);
    }
    // Not even the name fits: keep its end, where the extension is.
    while (path.size() > 1 && !fits(L"\x2026" + std::wstring(path))) path.remove_prefix(1);
    return L"\x2026" + std::wstring(path);
}
std::wstring joinPath(std::wstring_view dir, std::wstring_view name) {
    std::wstring r;
    r.reserve(dir.size() + name.size() + 1);
    r = dir;
    if (!r.empty() && r.back() != L'\\') r += L'\\';
    r += name;
    return r;
}
std::wstring_view parentPath(std::wstring_view p) {
    while (!p.empty() && p.back() == L'\\') p.remove_suffix(1);
    const size_t s = p.rfind(L'\\');
    if (s == std::wstring_view::npos) return {};
    return p.substr(0, s == 2 ? 3 : s);  // keep "C:\"
}
std::wstring_view fileName(std::wstring_view p) {
    const size_t s = p.rfind(L'\\');
    return s == std::wstring_view::npos ? p : p.substr(s + 1);
}

std::wstring formatSize(uint64_t bytes) {
    static const wchar_t* units[] = {L"B", L"KB", L"MB", L"GB", L"TB", L"PB"};
    int u = 0;
    double v = static_cast<double>(bytes);
    while (v >= 1023.95 && u < 5) {
        v /= 1024;
        ++u;
    }
    wchar_t buf[32];
    swprintf_s(buf, u == 0 ? L"%.0f %s" : v < 9.995 ? L"%.2f %s" : v < 99.95 ? L"%.1f %s" : L"%.0f %s", v, units[u]);
    if (g_comma)
        for (auto* p = buf; *p; ++p)
            if (*p == L'.') *p = L',';
    return buf;
}
std::wstring formatDelta(int64_t b) {
    const uint64_t magnitude = b < 0 ? uint64_t(0) - static_cast<uint64_t>(b) : static_cast<uint64_t>(b);
    return (b < 0 ? L"\x2212" : L"+") + formatSize(magnitude);
}
std::wstring formatCount(uint64_t n) {
    std::wstring s = std::to_wstring(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(i, 1, g_comma ? L'.' : L',');
    return s;
}
static bool localTime(uint32_t t, SYSTEMTIME& out) {
    if (!t) return false;
    const int64_t f = filetimeFromUnix(t);
    FILETIME ft{static_cast<DWORD>(f), static_cast<DWORD>(f >> 32)};
    SYSTEMTIME utc;
    return FileTimeToSystemTime(&ft, &utc) && SystemTimeToTzSpecificLocalTime(nullptr, &utc, &out);
}
std::wstring formatDate(uint32_t t) {
    SYSTEMTIME s;
    if (!localTime(t, s)) return L"\x2014";
    wchar_t buf[32];
    swprintf_s(buf, L"%04d-%02d-%02d", s.wYear, s.wMonth, s.wDay);
    return buf;
}
std::wstring formatDateTime(uint32_t t) {
    SYSTEMTIME s;
    if (!localTime(t, s)) return L"\x2014";
    wchar_t buf[40];
    swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d", s.wYear, s.wMonth, s.wDay, s.wHour, s.wMinute);
    return buf;
}
std::wstring formatPercent(double f) {
    wchar_t buf[32];
    swprintf_s(buf, L"%.1f%%", f * 100);
    if (g_comma)
        for (auto* p = buf; *p; ++p)
            if (*p == L'.') *p = L',';
    return buf;
}

}  // namespace dilim
