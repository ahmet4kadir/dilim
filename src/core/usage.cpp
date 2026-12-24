#include "usage.h"

#include <algorithm>

#include "text.h"

namespace dilim {

void UsageIndex::add(std::wstring_view path, uint32_t time, Source source) {
    if (!path.empty() && time) records_.push_back({fold(path), time, source});
}
void UsageIndex::finish() {
    std::sort(records_.begin(), records_.end(), [](const auto& a, const auto& b) { return a.path != b.path ? a.path < b.path : a.time > b.time; });
    records_.erase(std::unique(records_.begin(), records_.end(), [](const auto& a, const auto& b) { return a.path == b.path; }), records_.end());
}
const UsageRecord* UsageIndex::file(std::wstring_view path) const {
    const std::wstring key = fold(path);
    const auto it = std::lower_bound(records_.begin(), records_.end(), key, [](const auto& r, const std::wstring& k) { return r.path < k; });
    return it != records_.end() && it->path == key ? &*it : nullptr;
}
const UsageRecord* UsageIndex::newestUnder(std::wstring_view dir) const {
    std::wstring key = fold(dir);
    if (key.empty()) return nullptr;
    if (key.back() != L'\\') key += L'\\';
    const UsageRecord* best = nullptr;
    for (auto it = std::lower_bound(records_.begin(), records_.end(), key, [](const auto& r, const std::wstring& k) { return r.path < k; });
         it != records_.end() && it->path.starts_with(key); ++it)
        if (!best || it->time > best->time) best = &*it;
    return best;
}

UsageEstimate estimateUsage(const UsageFacts& f, uint32_t now) {
    UsageEstimate e;
    const auto sane = [&](uint32_t t) { return t > now ? 0 : t; };  // dates in the future are broken
    const uint32_t written = std::max(sane(f.created), sane(f.modified));
    const uint32_t accessed = sane(f.accessed);
    const bool accessUsable = f.accessTracked && !f.accessBulk && accessed;

    if (f.record && sane(f.record->time)) {
        e.lastUsed = std::max(written, f.record->time);
        e.evidence = f.record->source == Source::Steam     ? S::EvidenceSteam
                     : f.record->source == Source::Program ? S::EvidenceProgram
                                                           : S::EvidenceRecent;
        // Steam knows every session. The Windows lists miss some ways of
        // opening a file, so they need the access date to agree.
        e.confidence = f.record->source == Source::Steam ? Confidence::High : Confidence::Medium;
        if (accessUsable) {
            if (accessed > e.lastUsed + 30 * kDay) {
                e.lastUsed = accessed;
                e.evidence = S::EvidenceAccess;
                e.confidence = Confidence::Medium;
            } else {
                e.confidence = Confidence::High;
            }
        }
        return e;
    }
    if (accessUsable) {
        // Reading a file moves this date forward, so an old date means it was
        // not read since. That tracking was on the whole time is likely but
        // not certain, hence never "high".
        e.lastUsed = std::max(written, accessed);
        e.evidence = S::EvidenceAccess;
        e.confidence = Confidence::Medium;
        return e;
    }
    e.lastUsed = written;
    e.evidence = f.accessTracked && f.accessBulk ? S::EvidenceBulk : S::EvidenceNoTracking;
    e.confidence = Confidence::Low;
    return e;
}

bool accessDatesLookAlive(const FileTree& t, uint32_t now) {
    const uint32_t recent = now > 30 * kDay ? now - 30 * kDay : 0;
    int reads = 0;
    for (NodeId i = 1; i < t.count(); ++i) {
        const Node& n = t.node(i);
        if (n.flags & kDir) continue;
        const uint32_t born = std::max(n.mtime, uint32_t(n.createdDay) * kDay);
        if (n.atimeOrDir > recent && n.atimeOrDir <= now && n.atimeOrDir > born + 3 * kDay && ++reads >= 50) return true;
    }
    return false;
}

bool touchedInBulk(const FileTree& t, NodeId file) {
    const Node& n = t.node(file);
    if (n.atimeOrDir < (uint32_t(n.createdDay) + 2) * kDay) return false;  // never read again, nothing to distrust
    int files = 0, together = 0;
    t.forChildren(n.parent, [&](NodeId c) {
        if (t.isDir(c)) return;
        ++files;
        const uint32_t a = t.atime(c), b = n.atimeOrDir;
        together += (a > b ? a - b : b - a) <= 15 * 60;
    });
    return files >= 8 && together * 5 >= files * 4;
}

}  // namespace dilim
