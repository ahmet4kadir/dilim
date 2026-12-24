// Lists as CSV files for Excel and friends.
#pragma once
#include "../core/query.h"

namespace dilim {
void appendCsvRow(std::string& out, const std::vector<std::wstring>& cells, wchar_t separator);
// Size on disk and file size are plain byte counts. Returns false when the
// file could not be written; a half-written file is not left behind.
bool exportCsv(const Forest& forest, const std::vector<NodeRef>& items, const std::wstring& file);
// The folder and every folder inside it, parents first, largest first.
std::vector<NodeRef> foldersBelow(const FileTree& tree, NodeRef top);
}  // namespace dilim
