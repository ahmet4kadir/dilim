// File categories, derived from the extension.
#pragma once
#include "common.h"

namespace atlas {

enum class Category : uint8_t { Other, Apps, Video, Images, Archives, Audio, Documents, Code, DiskImages, Count };
constexpr int kCategoryCount = static_cast<int>(Category::Count);

// Extension without the dot; empty when there is none.
std::wstring_view extensionOf(std::wstring_view name);
Category categoryOf(std::wstring_view name);

}  // namespace atlas
