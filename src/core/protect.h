// Decides what may never be deleted. Checked twice: when a suggestion is
// made, and again immediately before anything is removed.
#pragma once
#include "strings.h"

namespace dilim {

// Locations the rules need to know. Filled in by the platform layer, or by a
// test with made-up paths.
struct KnownPaths {
    std::wstring profile, localAppData, roamingAppData, temp;
    std::wstring downloads, desktop, documents, pictures, music, videos;
    std::wstring windows, users;               // C:\Windows, C:\Users
    std::vector<std::wstring> programDirs;     // Program Files, ProgramData, ...
    std::vector<std::wstring> oneDrives;
    std::wstring self;                         // our own exe
    std::vector<std::wstring> excluded;        // chosen by the user in the settings
};

class Protection {
public:
    explicit Protection(KnownPaths paths) : p_(std::move(paths)) {}

    // S::Count means "may be deleted"; anything else is the reason why not.
    S check(std::wstring_view path) const;
    bool allowed(std::wstring_view path) const { return check(path) == S::Count; }

    // Top-level system trees that rules do not even look into.
    bool isSystemTree(std::wstring_view path) const;
    bool inOneDrive(std::wstring_view path) const;
    bool excluded(std::wstring_view path) const;  // at or below an excluded folder
    const KnownPaths& paths() const { return p_; }

private:
    KnownPaths p_;
};

}  // namespace dilim
