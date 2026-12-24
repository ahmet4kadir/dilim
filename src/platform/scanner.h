// Scans one volume or folder into a FileTree.
#pragma once
#include <atomic>

#include "../core/tree.h"
#include "volumes.h"

namespace dilim {

enum class ScanMode : uint8_t { Directory, Mft };

struct ScanProgress {
    std::atomic<uint64_t> files{0}, folders{0}, bytes{0};
    std::atomic<bool> cancel{false};
};

struct ScanOptions {
    bool allowMft = true;    // used only when elevated and scanning a whole NTFS volume
    bool gentle = true;      // low CPU priority, few threads
};

struct ScanResult {
    std::unique_ptr<FileTree> tree;
    Volume volume;
    ScanMode mode = ScanMode::Directory;
    bool cancelled = false;
    double seconds = 0;
    uint32_t finishedAt = 0;
    std::wstring fallbackReason;  // why the MFT could not be used, if it was tried
};

ScanResult scan(const std::wstring& root, const ScanOptions& options, ScanProgress& progress);

// Makes OneDrive placeholders visible as such to this process.
void exposeCloudPlaceholders();

namespace detail {
bool scanMft(const Volume& volume, FileTree& tree, ScanProgress& progress, std::wstring& error);
void scanDirectories(FileTree& tree, unsigned threads, bool gentle, ScanProgress& progress);
}  // namespace detail

}  // namespace dilim
