#pragma once
#include "../core/common.h"

namespace dilim {
// A field of a program's version resource: "FileDescription" of chrome.exe is
// "Google Chrome". Empty when there is none.
std::wstring versionText(const std::wstring& path, const wchar_t* field);
}  // namespace dilim
