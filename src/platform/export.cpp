#include "export.h"

#include <algorithm>

#include "../core/strings.h"
#include "../core/text.h"
#include "volumes.h"

namespace dilim {

void appendCsvRow(std::string& out, const std::vector<std::wstring>& cells, wchar_t separator) {
    std::wstring row;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (i) row += separator;
        const auto& c = cells[i];
        if (c.find_first_of(std::wstring(L"\"\r\n") + separator) == std::wstring::npos) {
            row += c;
            continue;
        }
        row += L'"';
        for (const wchar_t x : c) row.append(x == L'"' ? 2 : 1, x);
        row += L'"';
    }
    appendWtf8(out, row);
    out += "\r\n";
}

std::vector<NodeRef> foldersBelow(const FileTree& t, NodeRef top) {
    std::vector<NodeRef> out;
    std::vector<NodeId> stack{top.node};
    while (!stack.empty()) {
        const NodeId id = stack.back();
        stack.pop_back();
        out.push_back({top.tree, id});
        const auto kids = t.childrenBySize(id);
        for (auto c = kids.rbegin(); c != kids.rend(); ++c)
            if (t.isDir(*c) && !(t.node(*c).flags & kLink)) stack.push_back(*c);
    }
    return out;
}

bool exportCsv(const Forest& forest, const std::vector<NodeRef>& items, const std::wstring& file) {
    wchar_t list[8] = L",";  // Excel expects ";" where the comma is the decimal sign
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SLIST, list, 8);
    const wchar_t separator = list[0] ? list[0] : L',';
    const std::wstring temp = file + L".tmp";
    bool ok = true;
    {
        Handle f(CreateFileW(extendedPath(temp).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
        if (!f) return false;
        std::string block = "\xEF\xBB\xBF";
        const auto flush = [&] {
            DWORD done = 0;
            ok = ok && WriteFile(f.h, block.data(), DWORD(block.size()), &done, nullptr) && done == block.size();
            block.clear();
        };
        appendCsvRow(block, {tr(S::CsvPath), tr(S::CsvOnDisk), tr(S::CsvSize), tr(S::ColFiles), tr(S::ColModified), tr(S::ColAccessed)}, separator);
        for (const auto& r : items) {
            const auto& t = *forest[r.tree];
            if (!t.alive(r.node)) continue;
            const Node& n = t.node(r.node);
            appendCsvRow(block, {t.path(r.node), std::to_wstring(uint64_t(n.alloc)), std::to_wstring(uint64_t(n.size)), std::to_wstring(t.fileCount(r.node)), formatDate(t.newest(r.node)), t.atime(r.node) ? formatDate(t.atime(r.node)) : L""}, separator);
            if (block.size() > (1u << 20)) flush();
            if (!ok) break;
        }
        flush();
    }
    if (ok && MoveFileExW(extendedPath(temp).c_str(), extendedPath(file).c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    DeleteFileW(extendedPath(temp).c_str());
    return false;
}

}  // namespace dilim
