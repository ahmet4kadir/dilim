#include "startup.h"

#include "text.h"

namespace dilim {

std::wstring commandProgram(std::wstring_view c) {
    while (!c.empty() && c.front() == L' ') c.remove_prefix(1);
    if (c.starts_with(L'"')) {
        c.remove_prefix(1);
        return std::wstring(c.substr(0, c.find(L'"')));
    }
    // Unquoted paths may contain spaces; the program ends at the first ".exe"
    // that is followed by a space or nothing.
    for (size_t i = 4; i <= c.size(); ++i)
        if (equalsIgnoreCase(c.substr(i - 4, 4), L".exe") && (i == c.size() || c[i] == L' ')) return std::wstring(c.substr(0, i));
    return std::wstring(c.substr(0, c.find(L' ')));
}

bool startupEnabled(std::span<const uint8_t> state) { return state.empty() || !(state[0] & 1); }

std::vector<uint8_t> startupState(bool enabled, int64_t filetime) {
    std::vector<uint8_t> b(12);
    b[0] = enabled ? 2 : 3;
    if (!enabled) std::memcpy(b.data() + 4, &filetime, 8);
    return b;
}

}  // namespace dilim
