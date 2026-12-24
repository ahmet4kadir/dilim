#include "store.h"

#include <algorithm>
#include <map>

#include "../core/text.h"
#include "environment.h"

namespace dilim {
namespace {
constexpr size_t kKeepPerDisk = 40;
}

Store::Store(std::wstring folder) : folder_(std::move(folder)), history_(folder_ + L"\\history") {}

Settings Store::loadSettings() const {
    Settings s;
    if (PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_TURKISH) s.language = Language::Turkish;
    const std::string text = readFile(folder_ + L"\\settings.txt", 64 * 1024);
    std::map<std::string, int> values;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        if (const size_t eq = line.find('='); eq != std::string::npos) {
            if (line.starts_with("exclude=")) s.excluded.push_back(toWide(line.substr(eq + 1)));
            else values[line.substr(0, eq)] = atoi(line.c_str() + eq + 1);
        }
        at = end + 1;
    }
    const auto get = [&](const char* key, int fallback, int low, int high) {
        const auto it = values.find(key);
        return it == values.end() || it->second < low || it->second > high ? fallback : it->second;
    };
    s.language = static_cast<Language>(get("language", int(s.language), 0, 1));
    s.theme = get("theme", 0, 0, 2);
    s.gentle = get("gentle", 1, 0, 1) != 0;
    s.unusedDays = static_cast<uint32_t>(get("unusedDays", 180, 30, 3650));
    s.width = get("width", s.width, 640, 10000);
    s.height = get("height", s.height, 480, 10000);
    return s;
}

void Store::saveSettings(const Settings& s) const {
    CreateDirectoryW(folder_.c_str(), nullptr);
    std::string t;
    const auto put = [&](const char* k, int v) { t += std::string(k) + "=" + std::to_string(v) + "\n"; };
    put("language", int(s.language));
    put("theme", s.theme);
    put("gentle", s.gentle);
    put("unusedDays", int(s.unusedDays));
    put("width", s.width);
    put("height", s.height);
    for (const auto& e : s.excluded) t += "exclude=" + toWtf8(e) + "\n";
    writeFile(folder_ + L"\\settings.txt", t);
}

void Store::saveSnapshot(const Snapshot& s) const {
    CreateDirectoryW(folder_.c_str(), nullptr);
    CreateDirectoryW(history_.c_str(), nullptr);
    wchar_t name[64];
    swprintf_s(name, L"\\scan-%08x-%010u.txt", s.serial, s.time);
    writeFile(history_ + name, serialize(s));
    size_t seen = 0;
    for (const auto& i : snapshots())
        if (i.header.serial == s.serial && ++seen > kKeepPerDisk) DeleteFileW(i.file.c_str());
}

std::vector<Store::Item> Store::snapshots() const {
    std::vector<Item> out;
    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((history_ + L"\\scan-*.txt").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::wstring file = history_ + L"\\" + d.cFileName;
        if (auto s = parseSnapshot(readFile(file), true)) out.push_back({file, std::move(*s), (uint64_t(d.nFileSizeHigh) << 32) | d.nFileSizeLow});
    } while (FindNextFileW(h, &d));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.header.time > b.header.time; });
    return out;
}

std::optional<Snapshot> Store::load(const Item& item) const { return parseSnapshot(readFile(item.file)); }

void Store::clearHistory() const {
    for (const auto& i : snapshots()) DeleteFileW(i.file.c_str());
}

}  // namespace dilim
