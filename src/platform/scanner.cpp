#include "scanner.h"

#include <chrono>

#include "../core/text.h"

namespace atlas {

void exposeCloudPlaceholders() {
    using Fn = char(NTAPI*)(char);
    if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        if (const auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlSetProcessPlaceholderCompatibilityMode"))))
            fn(2);  // PHCM_EXPOSE_PLACEHOLDERS
}

ScanResult scan(const std::wstring& root, const ScanOptions& options, ScanProgress& progress) {
    const auto t0 = std::chrono::steady_clock::now();
    ScanResult r;
    r.volume = describeVolume(root);
    r.tree = std::make_unique<FileTree>(root);

    const bool wholeVolume = root.size() == 3 && r.volume.root.size() == 3;
    if (options.allowMft && wholeVolume && equalsIgnoreCase(r.volume.fileSystem, L"NTFS") && isElevated()) {
        if (detail::scanMft(r.volume, *r.tree, progress, r.fallbackReason)) {
            r.mode = ScanMode::Mft;
        } else if (!progress.cancel) {
            r.tree = std::make_unique<FileTree>(root);  // start over the ordinary way
            progress.files = progress.folders = progress.bytes = 0;
        }
    }
    if (r.mode == ScanMode::Directory && !progress.cancel) {
        const unsigned cores = std::max<unsigned>(1, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
        const unsigned threads = r.volume.rotational ? 1 : std::min(options.gentle ? 3u : 8u, cores);
        detail::scanDirectories(*r.tree, threads, options.gentle, progress);
    }
    r.cancelled = progress.cancel;
    if (!r.cancelled) r.tree->finish();
    r.finishedAt = unixNow();
    r.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    return r;
}

}  // namespace atlas
