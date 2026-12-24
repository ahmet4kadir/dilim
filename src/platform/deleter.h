// The only code in the program that removes files of the user. (A move that
// does not work out also removes its own unfinished copy, see mover.cpp.)
#pragma once
#include <functional>
#include <optional>

#include "../core/protect.h"

namespace dilim {

struct DeleteItem {
    std::wstring path;
    bool folder = false;
    uint64_t size = 0;    // as seen by the scan; files that changed since are left alone
    uint32_t mtime = 0;
    struct Copy {
        std::wstring path;
        uint64_t size;
        uint32_t mtime;
    };
    std::optional<Copy> mustExist;  // duplicates: the copy that has to survive
};

struct DeleteOptions {
    bool permanent = false;       // default: Recycle Bin
    std::wstring onlyUnder;       // when set, everything outside is refused (tests, development)
    HWND owner = nullptr;
};

// S::Count = may be deleted. Runs right before each deletion.
S precheck(const DeleteItem& item, const Protection& protection, const DeleteOptions& options);

// Returns one result per item: S::Count when it was removed, else the reason.
// Call from a worker thread. `progress` receives the number of finished items.
std::vector<S> deleteItems(const std::vector<DeleteItem>& items, const Protection& protection, const DeleteOptions& options,
                           const std::function<void(size_t)>& progress = {});

bool emptyBin(const std::wstring& driveRoot, HWND owner);

}  // namespace dilim
