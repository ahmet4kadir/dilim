// Moves files and folders to another disk. The order of the steps is what
// makes it safe: copy under a temporary name, compare every byte with the
// original, and only then touch the original. Whatever goes wrong before
// that point, the original stays exactly as it was.
#pragma once
#include <atomic>

#include "deleter.h"

namespace dilim {

struct MoveItem {
    std::wstring from, to;
    bool folder = false;
    uint64_t size = 0;   // files: as seen by the scan
    uint32_t mtime = 0;
};

struct MoveOptions {
    bool permanent = false;   // default: the original goes to the Recycle Bin
    bool leaveLink = true;    // folders: a junction at the old place
    std::wstring onlyUnder;   // when set, everything outside is refused (tests, development)
    HWND owner = nullptr;
};

enum class MoveStage : uint8_t { Copying, Comparing, Finishing };
struct MoveProgress {
    std::atomic<uint64_t> done = 0, total = 0;  // bytes; copying and comparing both count
    std::atomic<MoveStage> stage = MoveStage::Copying;
    std::atomic<bool> cancel = false;           // ignored once the original is being replaced
};

struct MoveResult {
    S why = S::Count;       // S::Count = moved; otherwise the original is untouched
    bool linked = false;
    std::wstring leftover;  // what could not be removed of the original
};
// Call from a worker thread.
MoveResult moveItem(const MoveItem& item, const Protection& protection, const MoveOptions& options, MoveProgress& progress);

// Where an item would go below `targetRoot`: personal folders keep their
// place inside the profile, everything else its path on the drive.
std::wstring moveTarget(std::wstring_view from, const KnownPaths& known, std::wstring_view targetRoot);

// How much the Recycle Bin of a drive takes. 0 = turned off, empty = unknown.
std::optional<uint64_t> binCapacity(const std::wstring& driveRoot);

}  // namespace dilim
