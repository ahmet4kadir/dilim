// Minimal readers for launcher files: Valve KeyValues and flat JSON strings.
#pragma once
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace dilim {

// Calls visit(path, value) for every key/value pair; path holds the enclosing
// section names plus the key. Stops quietly at malformed input.
void readVdf(std::string_view text, const std::function<void(const std::vector<std::string>&, const std::string&)>& visit);

// Value of the first "key": "string" pair; empty when absent.
std::string jsonString(std::string_view text, std::string_view key);

}  // namespace dilim
