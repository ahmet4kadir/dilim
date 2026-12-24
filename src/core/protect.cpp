#include "protect.h"

#include "text.h"

namespace dilim {
namespace {

bool isLetter(wchar_t c) { return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z'); }

// Only fully spelled-out "X:\a\b" paths are acceptable. Everything Windows
// would silently reinterpret ("..", "/", trailing dots, streams, devices) is
// refused, so the checks below see exactly what the file system will see.
bool isPlainLocalPath(std::wstring_view p) {
    if (p.size() < 3 || !isLetter(p[0]) || p[1] != L':' || p[2] != L'\\') return false;
    if (p.size() == 3) return true;
    for (std::wstring_view rest = p.substr(3);;) {
        const size_t end = std::min(rest.find(L'\\'), rest.size());
        const auto part = rest.substr(0, end);
        if (part.empty() || part.back() == L'.' || part.back() == L' ') return false;
        for (const wchar_t c : part)
            if (c < 32 || std::wstring_view(L"/:*?\"<>|").find(c) != std::wstring_view::npos) return false;
        if (end == rest.size()) return true;
        rest.remove_prefix(end + 1);
    }
}

// First component below the drive root.
std::wstring_view topComponent(std::wstring_view p) {
    p.remove_prefix(3);
    return p.substr(0, std::min(p.find(L'\\'), p.size()));
}

constexpr std::wstring_view kSystemTop[] = {
    L"Windows", L"Program Files", L"Program Files (x86)", L"Program Files (Arm)", L"ProgramData", L"System Volume Information",
    L"Recovery", L"Boot", L"EFI", L"Windows.old", L"Config.Msi", L"Documents and Settings", L"PerfLogs", L"MSOCache",
    L"bootmgr", L"BOOTNXT", L"BOOTSECT.BAK",
};

}  // namespace

bool Protection::isSystemTree(std::wstring_view path) const {
    if (path.size() <= 3) return false;
    const auto top = topComponent(path);
    // "$..." covers $Recycle.Bin, $WINDOWS.~BT, $MFT and friends.
    if (top.starts_with(L'$')) return true;
    for (const auto s : kSystemTop)
        if (equalsIgnoreCase(top, s)) return true;
    // pagefile.sys, hiberfil.sys, swapfile.sys, DumpStack.log.tmp
    if (top.size() == path.size() - 3 && (endsWithIgnoreCase(top, L".sys") || startsWithIgnoreCase(top, L"DumpStack.log"))) return true;
    if (!p_.windows.empty() && isSameOrUnder(path, p_.windows)) return true;
    for (const auto& d : p_.programDirs)
        if (!d.empty() && isSameOrUnder(path, d)) return true;
    return false;
}

S Protection::check(std::wstring_view path) const {
    if (!isPlainLocalPath(path)) return S::WhyInvalid;
    if (path.size() == 3) return S::WhyContainer;
    if (isSystemTree(path)) return S::WhyProtected;

    if (excluded(path)) return S::WhyExcluded;
    for (const auto& e : p_.excluded)
        if (!e.empty() && isSameOrUnder(e, path)) return S::WhyExcluded;

    const auto isOrContains = [&](const std::wstring& place) { return !place.empty() && isSameOrUnder(place, path); };
    if (isOrContains(p_.windows) || isOrContains(p_.self)) return S::WhyProtected;
    for (const auto& d : p_.programDirs)
        if (isOrContains(d)) return S::WhyProtected;

    // The folders themselves (and their parents) stay; their contents may go.
    for (const auto* c : {&p_.users, &p_.profile, &p_.localAppData, &p_.roamingAppData, &p_.temp, &p_.downloads, &p_.desktop,
                          &p_.documents, &p_.pictures, &p_.music, &p_.videos})
        if (isOrContains(*c)) return S::WhyContainer;
    for (const auto& c : p_.oneDrives)
        if (isOrContains(c)) return S::WhyContainer;

    if (!p_.users.empty() && isSameOrUnder(path, p_.users) && !isSameOrUnder(path, p_.profile) &&
        !isSameOrUnder(path, joinPath(p_.users, L"Public")))
        return S::WhyOtherUser;

    if (!p_.profile.empty() && isSameOrUnder(path, p_.profile)) {
        for (const auto* s : {L".ssh", L".gnupg", L".aws", L".azure", L".kube", L"AppData\\LocalLow"})
            if (equalsIgnoreCase(path, joinPath(p_.profile, s))) return S::WhyProtected;
        for (const auto* s : {L".ssh", L".gnupg", L".aws", L".azure", L".kube"})
            if (isSameOrUnder(path, joinPath(p_.profile, s))) return S::WhyProtected;
        if (equalsIgnoreCase(parentPath(path), p_.profile) && startsWithIgnoreCase(fileName(path), L"ntuser")) return S::WhyProtected;
    }
    if (!p_.roamingAppData.empty() && isSameOrUnder(path, joinPath(p_.roamingAppData, L"Microsoft"))) {
        // Credentials, encryption keys and the Start menu live here.
        return S::WhyProtected;
    }
    if (!p_.localAppData.empty()) {
        const std::wstring ms = joinPath(p_.localAppData, L"Microsoft");
        if (equalsIgnoreCase(path, ms) || equalsIgnoreCase(path, joinPath(p_.localAppData, L"Packages"))) return S::WhyProtected;
        for (const auto* s : {L"Credentials", L"Vault", L"Protect", L"WindowsApps"})
            if (isSameOrUnder(path, joinPath(ms, s))) return S::WhyProtected;
        const std::wstring shell = joinPath(ms, L"Windows");
        if (isSameOrUnder(path, shell) && !isSameOrUnder(path, joinPath(shell, L"INetCache"))) return S::WhyProtected;
    }
    return S::Count;
}

bool Protection::excluded(std::wstring_view path) const {
    for (const auto& e : p_.excluded)
        if (!e.empty() && isSameOrUnder(path, e)) return true;
    return false;
}

bool Protection::inOneDrive(std::wstring_view path) const {
    for (const auto& o : p_.oneDrives)
        if (!o.empty() && isSameOrUnder(path, o)) return true;
    return false;
}

}  // namespace dilim
