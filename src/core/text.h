// String helpers: lossless UTF-16 <-> 8-bit names, case folding, formatting.
#pragma once
#include <functional>
#include "common.h"

namespace dilim {

// WTF-8: like UTF-8, but lone surrogates (legal in NTFS names) survive the
// round trip. A lossy conversion could make us act on the wrong file.
void appendWtf8(std::string& out, std::wstring_view in);
void appendWide(std::wstring& out, std::string_view wtf8);
std::string toWtf8(std::wstring_view in);
std::wstring toWide(std::string_view in);

wchar_t foldChar(wchar_t c);                 // file-system style (ordinal, ignore case)
wchar_t foldSearchChar(wchar_t c);           // also maps Turkish dotted/dotless i to 'i'
std::wstring fold(std::wstring_view s);
std::wstring foldSearch(std::wstring_view s);
bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b);
bool startsWithIgnoreCase(std::wstring_view s, std::wstring_view prefix);
bool endsWithIgnoreCase(std::wstring_view s, std::wstring_view suffix);

// Path helpers work on plain "C:\dir\file" strings.
bool isSameOrUnder(std::wstring_view path, std::wstring_view dir);
// Shortens a path until fits() accepts it. The middle goes first: what a file
// is called matters more than the folders on the way to it.
std::wstring elidePath(std::wstring_view path, const std::function<bool(std::wstring_view)>& fits);
std::wstring joinPath(std::wstring_view dir, std::wstring_view name);
std::wstring_view parentPath(std::wstring_view path);
std::wstring_view fileName(std::wstring_view path);

std::wstring formatSize(uint64_t bytes);           // "1.23 GB" (binary units, as Explorer)
std::wstring formatDelta(int64_t bytes);           // "+1.23 GB"
std::wstring formatCount(uint64_t n);              // "1,234,567"
std::wstring formatDate(uint32_t unixTime);        // "2026-01-31"
std::wstring formatDateTime(uint32_t unixTime);    // "2026-01-31 14:05"
std::wstring formatPercent(double fraction);       // "12.3%"

void setDecimalComma(bool comma);  // Turkish number style

}  // namespace dilim
