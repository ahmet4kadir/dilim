#include "tools.h"

#include <algorithm>
#include <chrono>

#include "../core/text.h"

namespace dilim::mcp {
namespace {

constexpr const char* kTypes[] = {"other", "apps", "video", "images", "archives", "audio", "documents", "code", "disk_images"};
static_assert(std::size(kTypes) == kCategoryCount);
constexpr const char* kGroups[] = {"temp", "cache", "downloads", "duplicates", "developer", "unused", "games", "windows", "recycle_bin", "ai"};
static_assert(std::size(kGroups) == kGroupCount);
constexpr const char* kRisks[] = {"safe", "low", "medium", "high"};
constexpr const char* kConfidence[] = {"low", "medium", "high"};

Json text(const char* description) { return Json::object({{"type", "string"}, {"description", description}}); }
Json number(const char* description) { return Json::object({{"type", "integer"}, {"minimum", 0}, {"description", description}}); }
template <size_t N>
Json oneOf(const char* const (&values)[N], const char* description) {
    Json list = Json::array();
    for (const auto* v : values) list.add(v);
    return Json::object({{"type", "string"}, {"enum", std::move(list)}, {"description", description}});
}
Json schema(std::initializer_list<Json::Member> properties, std::initializer_list<const char*> required = {}) {
    Json need = Json::array();
    for (const auto* r : required) need.add(r);
    return Json::object({{"type", "object"}, {"properties", Json::object(properties)}, {"required", std::move(need)}, {"additionalProperties", false}});
}

[[noreturn]] void fail(const std::string& what) { throw ToolError(what); }

std::wstring wide(const Json& a, const char* key, bool required = false) {
    const Json* v = a.find(key);
    if (v && !v->isString()) fail(std::string(key) + " must be a string.");
    if (required && (!v || v->string().empty())) fail(std::string(key) + " is missing.");
    return v ? v->wide() : std::wstring();
}
uint64_t whole(const Json& a, const char* key, uint64_t fallback, uint64_t most) {
    const Json* v = a.find(key);
    if (!v) return fallback;
    const double d = v->isNumber() ? v->number() : -1;
    if (!(d >= 0)) fail(std::string(key) + " must be a number, 0 or more.");
    return d >= double(most) ? most : uint64_t(d);
}
template <size_t N>
int pick(const Json& a, const char* key, const char* const (&values)[N]) {
    const Json* v = a.find(key);
    if (!v) return -1;
    for (size_t i = 0; i < N; ++i)
        if (v->isString() && v->string() == values[i]) return int(i);
    fail(std::string(key) + " is not one of the allowed values.");
}

// "c:/Users/" -> "C:\Users"
std::wstring tidyPath(std::wstring p) {
    std::replace(p.begin(), p.end(), L'/', L'\\');
    if (p.size() == 2 && p[1] == L':') p += L'\\';
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    if (p.size() < 3 || p[1] != L':' || p[2] != L'\\') fail("Use a full path on a local disk, such as C:\\ or D:\\Films.");
    if (p[0] >= L'a' && p[0] <= L'z') p[0] -= 32;
    return p;
}

Json size(uint64_t bytes) { return formatSize(bytes); }
Json date(uint32_t t) { return t ? Json(formatDate(t)) : Json(); }

Json describeNode(const FileTree& t, NodeId id, bool withPath) {
    const Node& n = t.node(id);
    const bool dir = t.isDir(id);
    Json j = Json::object();
    if (withPath) j.set("path", t.path(id));
    else j.set("name", t.name(id));
    j.set("kind", dir ? "folder" : "file");
    j.set("size", size(n.alloc));
    j.set("bytes", uint64_t(n.alloc));
    if (dir) j.set("files", t.fileCount(id));
    else j.set("type", kTypes[int(n.category)]);
    j.set("modified", date(t.newest(id)));
    if (n.flags & kLink) j.set("note", "a link; not followed");
    else if (n.flags & kDenied) j.set("note", "could not be read, so its size is missing");
    else if ((n.flags & kCloud) && !dir) j.set("note", "content is only in the cloud");
    else if (n.flags & kHardLinkDup) j.set("note", "another name of a file that is already counted");
    return j;
}

// Shown to the user inside Dilim, so no line breaks or control characters.
std::wstring tidyReason(std::wstring r) {
    for (auto& c : r)
        if (c < 32 || c == 0x7F || (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069)) c = L' ';
    if (r.size() > 300) r.resize(300);
    return r;
}

}  // namespace

Sources realSources(std::shared_ptr<const Store> store) {
    const Settings settings = store->loadSettings();
    Sources s;
    s.volumes = listVolumes;
    s.scan = [gentle = settings.gentle](const std::wstring& root, ScanProgress& p) { return scan(root, ScanOptions{.allowMft = true, .gentle = gentle}, p); };
    // Read again each time, so a folder the user excludes counts at once.
    s.environment = [store](const Forest& f) { return loadEnvironment(f, store->loadSettings().excluded); };
    s.health = readDisks;
    s.history = [store](const std::wstring& root) {
        std::vector<Snapshot> out;
        for (const auto& i : store->snapshots())
            if (equalsIgnoreCase(i.header.root, root))
                if (auto full = store->load(i)) out.push_back(std::move(*full));
        return out;
    };
    s.propose = [store](const std::vector<Proposal>& p) { return store->addProposals(p); };
    s.unusedDays = settings.unusedDays;
    return s;
}

Toolbox::Toolbox(Sources s) : s_(std::move(s)) {
    const Json none = schema({});
    tools_ = {
        {"list_disks", "List disks", "Lists the local disks with their total and free space, and says which ones have been scanned.", none, true},
        {"scan_disk", "Scan a disk", "Measures a disk (C:\\) or a single folder. Needed once before the other tools can answer about it. A whole disk can take a minute or more: if the answer says \"scanning\", call it again to keep waiting. Reads names, sizes and dates only.",
         schema({{"path", text("Disk or folder, such as C:\\ or D:\\Films")}, {"refresh", Json::object({{"type", "boolean"}, {"description", "Scan again even if there is a result already"}})}}, {"path"}), true},
        {"list_folder", "Look into a folder", "Lists what is directly inside a folder, largest first, with sizes that include all subfolders. Start at the disk and go down to find what takes the space.",
         schema({{"path", text("Full path of a scanned disk or folder")}, {"limit", number("How many entries, 50 by default, at most 500")}}, {"path"}), true},
        {"find_files", "Find files", "Finds files by name, type, size and age, largest first. Also returns how many match and what they add up to.",
         schema({{"text", text("Part of the file name, or a pattern with * and ?")},
                 {"extension", text("Such as mp4")},
                 {"type", oneOf(kTypes, "Kind of file")},
                 {"min_bytes", number("Only files of at least this size on disk")},
                 {"not_modified_for_days", number("Only files that have not changed for this many days")},
                 {"under", text("Only inside this folder")},
                 {"limit", number("How many files, 50 by default, at most 500")}}),
         true},
        {"file_types", "Summarise file types", "Adds up the scanned disks by kind of file and by extension.", none, true},
        {"cleanup_suggestions", "Dilim's own suggestions", "What Dilim's rules found: temporary files, caches, old downloads, developer leftovers, unused large files and games. Each has a reason, a risk and an estimate of the last use. \"high\" risk means it may be personal and the only copy. Look here before proposing anything yourself.",
         schema({{"group", oneOf(kGroups, "Only this group")}, {"limit", number("How many, 100 by default, at most 500")}}), true},
        {"what_grew", "What grew", "Compares the newest scan that the Dilim window saved for a disk with an older one and lists the folders that changed most.",
         schema({{"disk", text("Such as C:\\")}, {"days", number("Compare with the state this many days earlier, 30 by default")}}, {"disk"}), true},
        {"disk_health", "Disk health", "Temperature, wear, hours and errors as the disks report them.", none, true},
        {"suggest_cleanup", "Suggest what could be deleted", "Puts files or folders on a list in the Dilim window (Cleanup, \"Suggested by AI\"). Nothing is deleted: the user looks at the list and decides. Protected system locations and installed programs are refused. Only propose what you have looked at with the other tools, and be careful with personal files.",
         schema({{"items", Json::object({{"type", "array"}, {"maxItems", 100}, {"description", "What could go"},
                                         {"items", schema({{"path", text("Full path of the file or folder")}, {"reason", text("Why it can go, in one or two sentences, in the user's language")}}, {"path", "reason"})}})}},
                {"items"}),
         false},
    };
}

Toolbox::~Toolbox() {
    for (auto& d : disks_) d.progress.cancel = true;
    for (auto& d : disks_)
        if (d.thread.joinable()) d.thread.join();
}

void Toolbox::release() {
    if (std::any_of(disks_.begin(), disks_.end(), [](const Disk& d) { return !d.done; })) return;
    for (auto& d : disks_)
        if (d.thread.joinable()) d.thread.join();
    disks_.clear();
    found_ = {};
    environment_.reset();
    analyzed_ = 0;
}

Json Toolbox::call(std::string_view name, const Json& a) {
    if (name == "list_disks") return listDisks();
    if (name == "scan_disk") return scanDisk(a);
    if (name == "list_folder") return listFolder(a);
    if (name == "find_files") return findFiles(a);
    if (name == "file_types") return fileTypes(a);
    if (name == "cleanup_suggestions") return suggestions(a);
    if (name == "what_grew") return growth(a);
    if (name == "disk_health") return health();
    if (name == "suggest_cleanup") return propose(a);
    fail("Unknown tool.");
}

std::vector<Toolbox::Disk*> Toolbox::ready() {
    std::vector<Disk*> out;
    for (auto& d : disks_)
        if (d.done && d.result.tree) out.push_back(&d);
    return out;
}
Forest Toolbox::forest() {
    Forest f;
    for (const auto* d : ready()) f.push_back(d->result.tree.get());
    if (f.empty()) fail("Nothing has been scanned yet. Call scan_disk first.");
    return f;
}
NodeRef Toolbox::locate(const std::wstring& path) {
    const auto list = ready();
    for (size_t i = 0; i < list.size(); ++i) {
        const auto& t = *list[i]->result.tree;
        if (!isSameOrUnder(path, t.rootPath())) continue;
        const NodeId id = t.find(path);
        if (id == kNoNode) fail("Not found in the scan: " + toWtf8(path) + ". It may be new, or the name may differ; look at its parent folder.");
        return {uint16_t(i), id};
    }
    fail("Not scanned yet: " + toWtf8(path) + ". Call scan_disk first.");
}
const Environment& Toolbox::environment() {
    const Forest f = forest();
    if (!environment_) environment_ = s_.environment(f);
    return *environment_;
}

Json Toolbox::listDisks() {
    Json out = Json::array();
    for (const auto& v : s_.volumes()) {
        Json j = Json::object({{"disk", v.root}, {"label", v.label}, {"total", size(v.total)}, {"used", size(v.used())}, {"free", size(v.free)}, {"free_bytes", v.free}});
        const auto d = std::find_if(disks_.begin(), disks_.end(), [&](const Disk& x) { return equalsIgnoreCase(x.root, v.root); });
        j.set("scan", d == disks_.end() ? "not scanned" : d->done ? "ready" : "scanning");
        out.add(std::move(j));
    }
    return Json::object({{"disks", std::move(out)}});
}

Json Toolbox::describe(const Disk& d) const {
    if (!d.done)
        return Json::object({{"status", "scanning"}, {"path", d.root}, {"files_so_far", uint64_t(d.progress.files)}, {"next", "Call scan_disk with the same path again to keep waiting."}});
    const auto& t = *d.result.tree;
    Json j = Json::object({{"status", "ready"}, {"path", d.root}, {"size", size(t.node(0).alloc)}, {"bytes", uint64_t(t.node(0).alloc)}, {"files", t.fileCount(0)}, {"scanned", formatDateTime(d.result.finishedAt)}});
    if (t.deniedCount()) j.set("unreadable_folders", t.deniedCount());
    return j;
}

Json Toolbox::scanDisk(const Json& a) {
    const std::wstring root = tidyPath(wide(a, "path", true));
    const Json* again = a.find("refresh");
    const bool refresh = again && again->flag();
    auto d = std::find_if(disks_.begin(), disks_.end(), [&](const Disk& x) { return equalsIgnoreCase(x.root, root); });
    if (d == disks_.end() && !refresh)  // part of a disk that is there already
        d = std::find_if(disks_.begin(), disks_.end(), [&](const Disk& x) { return isSameOrUnder(root, x.root); });
    if (d != disks_.end() && d->done && refresh) {
        if (d->thread.joinable()) d->thread.join();
        disks_.erase(d);
        d = disks_.end();
    }
    if (d == disks_.end()) {
        const auto volumes = s_.volumes();
        if (std::none_of(volumes.begin(), volumes.end(), [&](const Volume& v) { return isSameOrUnder(root, v.root); })) fail("There is no such local disk. list_disks shows them.");
        // Scans of parts of it would make files count twice.
        for (auto it = disks_.begin(); it != disks_.end();) {
            if (!isSameOrUnder(it->root, root)) {
                ++it;
                continue;
            }
            it->progress.cancel = true;
            if (it->thread.joinable()) it->thread.join();
            it = disks_.erase(it);
        }
        environment_.reset();
        d = disks_.emplace(disks_.end());
        d->root = root;
        d->thread = std::thread([disk = &*d, scan = s_.scan] {
            try {
                disk->result = scan(disk->root, disk->progress);
            } catch (const std::exception&) {
                disk->result.tree.reset();
            }
            disk->done = true;
        });
        analyzed_ = 0;
    }
    for (unsigned waited = 0; !d->done && waited < s_.waitMs; waited += 50) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    if (d->done) {
        if (d->thread.joinable()) {  // seen for the first time
            d->thread.join();
            environment_.reset();
            analyzed_ = 0;
        }
        const bool empty = !d->result.tree || (d->result.tree->count() <= 1 && d->result.tree->deniedCount() == 0 && GetFileAttributesW(extendedPath(root).c_str()) == INVALID_FILE_ATTRIBUTES);
        if (empty) {
            disks_.erase(d);
            fail("Could not scan " + toWtf8(root) + ". Is it an existing folder?");
        }
    }
    return describe(*d);
}

Json Toolbox::listFolder(const Json& a) {
    const NodeRef r = locate(tidyPath(wide(a, "path", true)));
    const size_t limit = size_t(whole(a, "limit", 50, 500));
    const FileTree& t = *forest()[r.tree];
    if (!t.isDir(r.node)) fail("That is a file, not a folder.");
    Json out = describeNode(t, r.node, true), entries = Json::array();
    const auto kids = t.childrenBySize(r.node);
    uint64_t rest = 0;
    for (size_t i = 0; i < kids.size(); ++i) {
        if (i < limit) entries.add(describeNode(t, kids[i], false));
        else rest += t.node(kids[i]).alloc;
    }
    out.set("entries", std::move(entries));
    if (kids.size() > limit) out.set("not_listed", Json::object({{"entries", uint64_t(kids.size() - limit)}, {"size", size(rest)}}));
    return out;
}

Json Toolbox::findFiles(const Json& a) {
    const Forest f = forest();
    Filter q;
    q.text = wide(a, "text");
    q.category = pick(a, "type", kTypes);
    q.minBytes = whole(a, "min_bytes", 0, UINT64_MAX / 2);
    std::string ext = toWtf8(fold(wide(a, "extension")));
    if (ext.starts_with('.')) ext.erase(0, 1);
    for (auto& c : ext)
        if (c >= 'A' && c <= 'Z') c += 32;
    q.extension = ext;
    if (const uint64_t days = whole(a, "not_modified_for_days", 0, 36500)) q.modifiedBefore = uint32_t(std::max<int64_t>(1, int64_t(unixNow()) - int64_t(days) * kDay));
    if (const auto under = wide(a, "under"); !under.empty()) {
        q.under = locate(tidyPath(under));
        if (!f[q.under.tree]->isDir(q.under.node)) fail("\"under\" must be a folder.");
    }
    const auto r = query(f, q, size_t(whole(a, "limit", 50, 500)));
    Json files = Json::array();
    for (const auto& x : r.top) {
        Json j = describeNode(*f[x.tree], x.node, true);
        if (const uint32_t opened = f[x.tree]->atime(x.node)) j.set("last_access_date", date(opened));
        files.add(std::move(j));
    }
    return Json::object({{"matches", r.count}, {"total_size", size(r.bytes)}, {"total_bytes", r.bytes}, {"files", std::move(files)}});
}

Json Toolbox::fileTypes(const Json&) {
    const auto s = summarizeTypes(forest(), 40);
    Json types = Json::array(), extensions = Json::array();
    for (int i = 0; i < kCategoryCount; ++i)
        if (s.count[i]) types.add(Json::object({{"type", kTypes[i]}, {"files", s.count[i]}, {"size", size(s.bytes[i])}, {"bytes", s.bytes[i]}}));
    for (const auto& e : s.extensions) extensions.add(Json::object({{"extension", e.extension.empty() ? "(none)" : e.extension}, {"type", kTypes[int(e.category)]}, {"files", e.count}, {"size", size(e.bytes)}, {"bytes", e.bytes}}));
    return Json::object({{"types", std::move(types)}, {"largest_extensions", std::move(extensions)}});
}

Json Toolbox::suggestions(const Json& a) {
    const int group = pick(a, "group", kGroups);
    const size_t limit = size_t(whole(a, "limit", 100, 500));
    const Forest f = forest();
    const Environment& env = environment();
    if (analyzed_ != f.size()) {
        found_ = findSuggestions({f, &env.protection, &env.usage, env.apps, env.bins, env.now, s_.unusedDays, nullptr});
        analyzed_ = f.size();
    }
    Json list = Json::array();
    size_t matching = 0;
    uint64_t bytes[std::size(kRisks)] = {};
    for (const auto& s : found_) {
        if (group >= 0 && int(s.group) != group) continue;
        bytes[int(s.risk)] += s.bytes;
        if (++matching > limit) continue;
        Json j = Json::object({{"title", s.title}, {"group", kGroups[int(s.group)]}, {"location", s.location}, {"size", size(s.bytes)}, {"bytes", s.bytes}, {"risk", kRisks[int(s.risk)]}, {"reason", s.reason.str()}});
        if (s.note) j.set("note", s.note.str());
        if (s.usage.lastUsed) j.set("last_used", date(s.usage.lastUsed)), j.set("last_used_confidence", kConfidence[int(s.usage.confidence)]);
        if (s.items.size() > 1) j.set("places", uint64_t(s.items.size()));
        list.add(std::move(j));
    }
    Json byRisk = Json::object();
    for (size_t i = 0; i < std::size(kRisks); ++i) byRisk.set(kRisks[i], size(bytes[i]));
    Json out = Json::object({{"count", uint64_t(matching)}, {"size_by_risk", std::move(byRisk)}, {"about_sizes", "The same files can be in more than one suggestion, so these do not add up."}, {"suggestions", std::move(list)}});
    if (group < 0 || group == int(Group::Duplicates)) out.set("note", "Duplicates are not included: finding them means reading file contents, which only the Dilim window does.");
    return out;
}

Json Toolbox::growth(const Json& a) {
    const std::wstring root = tidyPath(wide(a, "disk", true));
    const uint32_t days = uint32_t(whole(a, "days", 30, 36500));
    const auto list = s_.history(root);
    if (list.size() < 2) fail("There are not two saved scans of this disk yet. The Dilim window saves one with every scan.");
    const Snapshot& now = list.front();
    const Snapshot* before = &list.back();
    for (const auto& s : list)
        if (&s != &now && uint64_t(s.time) + uint64_t(days) * kDay <= now.time) {
            before = &s;
            break;
        }
    Json changes = Json::array();
    const auto all = compare(*before, now);
    for (size_t i = 0; i < std::min<size_t>(all.size(), 50); ++i) {
        const auto& c = all[i];
        changes.add(Json::object({{"folder", joinPath(root, c.path)}, {"change", formatDelta(c.delta())}, {"change_bytes", c.delta()}, {"now", size(c.after)}}));
    }
    return Json::object({{"disk", root}, {"from", date(before->time)}, {"to", date(now.time)}, {"used_change", formatDelta(int64_t(now.used) - int64_t(before->used))}, {"changes", std::move(changes)}});
}

Json Toolbox::health() {
    constexpr const char* conditions[] = {"unknown", "good", "watch", "bad"};
    Json list = Json::array();
    for (const auto& d : s_.health()) {
        const auto v = judge(d);
        Json j = Json::object({{"model", d.model}, {"disks", d.letters}, {"size", size(d.size)}, {"condition", conditions[int(v.condition)]}});
        if (d.temperature) j.set("temperature_celsius", *d.temperature);
        if (d.lifeUsed) j.set("life_used_percent", *d.lifeUsed);
        if (d.hours) j.set("hours_powered_on", *d.hours);
        if (d.written) j.set("written", size(*d.written));
        Json reasons = Json::array();
        for (const auto& r : v.reasons) reasons.add(r.str());
        j.set("remarks", std::move(reasons));
        list.add(std::move(j));
    }
    return Json::object({{"disks", std::move(list)}});
}

Json Toolbox::propose(const Json& a) {
    const Json* items = a.find("items");
    if (!items || !items->isArray() || items->items().empty()) fail("items must be a list with at least one entry.");
    if (items->items().size() > 100) fail("At most 100 items at a time.");
    environment_.reset();  // the user may have excluded a folder meanwhile
    const Environment& env = environment();
    const Forest f = forest();
    std::vector<Proposal> good;
    Json listed = Json::array(), refused = Json::array();
    for (const auto& i : items->items()) {
        std::wstring path;
        const auto no = [&](const std::string& why) { refused.add(Json::object({{"path", path}, {"why", why}})); };
        if (!i.isObject()) {
            no("must be an object with path and reason");
            continue;
        }
        try {
            path = wide(i, "path", true);
            const std::wstring reason = tidyReason(wide(i, "reason", true));
            path = tidyPath(path);
            const NodeRef r = locate(path);
            const FileTree& t = *f[r.tree];
            path = t.path(r.node);  // as it is really written
            if (t.node(r.node).flags & kLink) no("a link, not a real folder");
            else if (const S why = whyNotProposable(env.protection, env.apps, path); why != S::Count) no(toWtf8(tr(why)));
            else {
                good.push_back({path, reason, unixNow()});
                listed.add(Json::object({{"path", path}, {"size", size(t.node(r.node).alloc)}}));
            }
        } catch (const ToolError& e) {
            no(e.what());
        }
    }
    Json out = Json::object();
    if (!good.empty()) {
        const size_t waiting = s_.propose(good);
        if (!waiting) fail("The list could not be saved.");
        out.set("waiting_for_the_user", uint64_t(waiting));
    }
    out.set("listed", std::move(listed));
    out.set("refused", std::move(refused));
    out.set("next", good.empty() ? "Nothing was added to the list." : "Nothing was deleted. Tell the user to open Dilim and look at Cleanup, \"Suggested by AI\". The disk has to be scanned there as well.");
    return out;
}

}  // namespace dilim::mcp
