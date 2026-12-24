#pragma once
#include <map>

#include "../src/core/rules.h"
#include "../src/core/text.h"
#include "doctest.h"

namespace doctest {
template <>
struct StringMaker<std::wstring> {
    static String convert(const std::wstring& s) { return atlas::toWtf8(s).c_str(); }
};
template <>
struct StringMaker<atlas::S> {
    static String convert(atlas::S s) { return s == atlas::S::Count ? "ok" : atlas::toWtf8(atlas::tr(s, atlas::Language::English)).c_str(); }
};
}  // namespace doctest

namespace test {
using namespace atlas;

constexpr uint32_t kNow = 1'790'000'000;  // September 2026
inline uint32_t daysAgo(uint32_t d) { return kNow - d * kDay; }

// Builds a FileTree from a list of paths.
struct FakeDisk {
    struct Spec {
        uint64_t size = 0, alloc = 0;
        uint32_t mtime = daysAgo(400), atime = daysAgo(400), created = daysAgo(400);
        uint8_t flags = 0;
        uint64_t id = 0;
        std::map<std::wstring, Spec> kids;
    };
    std::wstring rootPath;
    Spec root;
    explicit FakeDisk(std::wstring r) : rootPath(std::move(r)) { root.flags = kDir; }

    Spec& at(std::wstring_view path) {
        Spec* s = &root;
        while (!path.empty()) {
            const size_t end = std::min(path.find(L'\\'), path.size());
            s->flags |= kDir;
            s = &s->kids[std::wstring(path.substr(0, end))];
            path.remove_prefix(std::min(end + 1, path.size()));
        }
        return *s;
    }
    Spec& file(std::wstring_view path, uint64_t bytes, uint32_t age = 400) {
        Spec& s = at(path);
        s.size = s.alloc = bytes;
        s.mtime = s.atime = s.created = daysAgo(age);
        return s;
    }
    Spec& dir(std::wstring_view path, uint32_t age = 400) {
        Spec& s = at(path);
        s.flags |= kDir;
        s.mtime = s.created = daysAgo(age);
        return s;
    }
    std::unique_ptr<FileTree> build() const {
        auto t = std::make_unique<FileTree>(rootPath);
        add(*t, 0, root);
        t->finish();
        return t;
    }

private:
    static void add(FileTree& t, NodeId parent, const Spec& s) {
        if (s.kids.empty()) return;
        ChildBatch b;
        for (const auto& [name, k] : s.kids)
            b.add({name, k.size, k.alloc, k.mtime, (k.flags & kDir) ? 0 : k.atime, uint16_t(k.created / kDay), k.flags, k.id});
        const NodeId first = t.addChildren(parent, b);
        NodeId i = 0;
        for (const auto& [name, k] : s.kids) add(t, first + i++, k);
    }
};

inline KnownPaths fakePaths() {
    KnownPaths p;
    p.users = L"C:\\Users";
    p.profile = L"C:\\Users\\alex";
    p.localAppData = L"C:\\Users\\alex\\AppData\\Local";
    p.roamingAppData = L"C:\\Users\\alex\\AppData\\Roaming";
    p.temp = L"C:\\Users\\alex\\AppData\\Local\\Temp";
    p.downloads = L"C:\\Users\\alex\\Downloads";
    p.desktop = L"C:\\Users\\alex\\Desktop";
    p.documents = L"C:\\Users\\alex\\OneDrive\\Documents";
    p.pictures = L"C:\\Users\\alex\\Pictures";
    p.windows = L"C:\\Windows";
    p.programDirs = {L"C:\\Program Files", L"C:\\Program Files (x86)", L"C:\\ProgramData"};
    p.oneDrives = {L"C:\\Users\\alex\\OneDrive"};
    p.self = L"D:\\Tools\\DiskAtlas.exe";
    return p;
}
}  // namespace test
