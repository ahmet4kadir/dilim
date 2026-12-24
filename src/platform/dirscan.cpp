// Ordinary scan: reads folder listings with a few threads. File contents are
// never opened, so nothing is downloaded and no access time changes.
#include <condition_variable>
#include <system_error>
#include <thread>

#include "../core/scanflags.h"
#include "../core/text.h"
#include "scanner.h"

namespace dilim::detail {
namespace {

struct Pending {
    std::wstring path;
    NodeId node;
};

class DirectoryScanner {
public:
    DirectoryScanner(FileTree& tree, bool gentle, ScanProgress& progress) : tree_(tree), gentle_(gentle), progress_(progress) {
        stack_.push_back({tree.rootPath(), FileTree::root()});
    }

    void run(unsigned threads) {
        std::vector<std::thread> pool;
        for (unsigned i = 1; i < threads; ++i) {
            try {
                pool.emplace_back([this] { work(); });
            } catch (const std::system_error&) {
                break;  // fewer threads is fine
            }
        }
        work();
        for (auto& t : pool) t.join();
        if (error_) std::rethrow_exception(error_);
    }

private:
    void work() {
        const int before = GetThreadPriority(GetCurrentThread());
        if (gentle_) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
        try {
            const auto buffer = std::make_unique<uint64_t[]>(kBuffer / 8);
            ChildBatch batch;
            std::vector<Pending> found;
            for (Pending job; take(job);) {
                found.clear();
                scanOne(job, reinterpret_cast<uint8_t*>(buffer.get()), batch, found);
                done(found);
            }
        } catch (...) {
            std::lock_guard guard(lock_);
            if (!error_) error_ = std::current_exception();
            stop_ = true;
            wake_.notify_all();
        }
        SetThreadPriority(GetCurrentThread(), before);
    }

    bool take(Pending& job) {
        std::unique_lock guard(lock_);
        wake_.wait(guard, [&] { return stop_ || progress_.cancel || !stack_.empty() || active_ == 0; });
        if (stop_ || progress_.cancel || stack_.empty()) {
            wake_.notify_all();
            return false;
        }
        job = std::move(stack_.back());  // depth first keeps the stack small
        stack_.pop_back();
        ++active_;
        return true;
    }

    void done(std::vector<Pending>& found) {
        std::lock_guard guard(lock_);
        for (auto& p : found) stack_.push_back(std::move(p));
        --active_;
        if (active_ == 0 || !found.empty()) wake_.notify_all();
    }

    void scanOne(const Pending& job, uint8_t* buffer, ChildBatch& batch, std::vector<Pending>& found) {
        // OPEN_REPARSE_POINT: if the folder was swapped for a junction since we
        // listed it, we get the junction itself instead of its target.
        // OPEN_NO_RECALL: cloud folders are listed as they are on this disk.
        Handle dir(CreateFileW(extendedPath(job.path).c_str(), FILE_LIST_DIRECTORY | SYNCHRONIZE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_OPEN_NO_RECALL, nullptr));
        if (!dir) {
            tree_.markDenied(job.node);
            return;
        }
        batch.clear();
        uint64_t bytes = 0, files = 0;
        const bool complete = listWithIds(dir.h, buffer, batch, bytes, files) || listBasic(dir.h, buffer, batch, bytes, files);
        if (!complete && batch.size() == 0) {
            tree_.markDenied(job.node);
            return;
        }
        if (batch.size() == 0) return;
        const NodeId first = tree_.addChildren(job.node, batch);
        for (size_t i = 0; i < batch.size(); ++i) {
            const uint8_t f = batch.flags(i);
            if (!(f & kDir) || (f & kLink)) continue;
            if (f & kCloud) continue;  // folder whose listing is not on this disk
            found.push_back({joinPath(job.path, batch.name(i)), static_cast<NodeId>(first + i)});
        }
        progress_.files += files;
        progress_.folders += 1;
        progress_.bytes += bytes;
    }

    template <typename Info>
    static void addEntry(const Info& e, uint32_t tag, uint64_t id, ChildBatch& batch, uint64_t& bytes, uint64_t& files) {
        const std::wstring_view name(e.FileName, e.FileNameLength / sizeof(wchar_t));
        if (name == L"." || name == L"..") return;
        Entry x;
        x.name = name;
        x.flags = flagsFromAttributes(e.FileAttributes);
        if (e.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) x.flags |= flagsFromReparseTag(tag);
        x.mtime = unixFromFiletime(e.LastWriteTime.QuadPart);
        x.createdDay = static_cast<uint16_t>(unixFromFiletime(e.CreationTime.QuadPart) / kDay);
        if (e.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            x.flags |= kDir;
            // Synced OneDrive folders may carry the offline bit although their
            // listing is local; only "recall on open" means it is missing.
            if (!(e.FileAttributes & kAttrRecallOnOpen)) x.flags &= ~kCloud;
        } else {
            x.atime = unixFromFiletime(e.LastAccessTime.QuadPart);
            x.size = static_cast<uint64_t>(e.EndOfFile.QuadPart);
            x.alloc = static_cast<uint64_t>(e.AllocationSize.QuadPart);
            // Tiny files live inside their MFT record and occupy no clusters;
            // NTFS reports them here with an 8-byte granularity.
            if (x.alloc < 1024 && x.alloc % 512 != 0) x.alloc = 0;
            x.fileId = id;
            bytes += x.alloc;
            ++files;
        }
        batch.add(x);
    }

    template <typename Info, typename TagOf, typename IdOf>
    bool list(HANDLE dir, FILE_INFO_BY_HANDLE_CLASS restart, FILE_INFO_BY_HANDLE_CLASS next, uint8_t* buffer, ChildBatch& batch,
              uint64_t& bytes, uint64_t& files, TagOf tagOf, IdOf idOf) {
        for (auto cls = restart;; cls = next) {
            if (!GetFileInformationByHandleEx(dir, cls, buffer, kBuffer)) return GetLastError() == ERROR_NO_MORE_FILES;
            for (const uint8_t* p = buffer;;) {
                const Info& e = *reinterpret_cast<const Info*>(p);
                addEntry(e, tagOf(e), idOf(e), batch, bytes, files);
                if (!e.NextEntryOffset) break;
                p += e.NextEntryOffset;
            }
            if (progress_.cancel) return true;
        }
    }

    bool listWithIds(HANDLE dir, uint8_t* buffer, ChildBatch& batch, uint64_t& bytes, uint64_t& files) {
        return list<FILE_ID_EXTD_DIR_INFO>(
            dir, FileIdExtdDirectoryRestartInfo, FileIdExtdDirectoryInfo, buffer, batch, bytes, files,
            [](const auto& e) { return e.ReparsePointTag; },
            [](const auto& e) {
                uint64_t lo, hi;
                std::memcpy(&lo, e.FileId.Identifier, 8);
                std::memcpy(&hi, e.FileId.Identifier + 8, 8);
                return hi ? 0 : lo;
            });
    }
    // FAT and exFAT do not support the call above; they have no links either.
    bool listBasic(HANDLE dir, uint8_t* buffer, ChildBatch& batch, uint64_t& bytes, uint64_t& files) {
        if (batch.size()) return false;
        return list<FILE_FULL_DIR_INFO>(
            dir, FileFullDirectoryRestartInfo, FileFullDirectoryInfo, buffer, batch, bytes, files,
            [](const auto& e) { return e.EaSize; },  // holds the tag for reparse points
            [](const auto&) { return uint64_t(0); });
    }

    static constexpr DWORD kBuffer = 64 * 1024;
    FileTree& tree_;
    const bool gentle_;
    ScanProgress& progress_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::vector<Pending> stack_;
    unsigned active_ = 0;
    bool stop_ = false;
    std::exception_ptr error_;
};

}  // namespace

void scanDirectories(FileTree& tree, unsigned threads, bool gentle, ScanProgress& progress) {
    DirectoryScanner(tree, gentle, progress).run(threads);
}

}  // namespace dilim::detail
