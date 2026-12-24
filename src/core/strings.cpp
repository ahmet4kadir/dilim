#include "strings.h"

#include "text.h"

namespace atlas {
namespace {
struct Pair {
    const wchar_t* text[2];
};
constexpr Pair kStrings[] = {
#define X(id, en, tr) {{en, tr}},
    ATLAS_STRINGS(X)
#undef X
};
static_assert(std::size(kStrings) == static_cast<size_t>(S::Count));
Language g_language = Language::English;

template <typename Args>
std::wstring formatImpl(const wchar_t* p, const Args& args) {
    std::wstring out;
    for (; *p; ++p) {
        if (p[0] == L'{' && p[1] >= L'0' && p[1] <= L'9' && p[2] == L'}') {
            const size_t i = p[1] - L'0';
            if (i < args.size()) out += *(args.begin() + i);
            p += 2;
        } else {
            out += *p;
        }
    }
    return out;
}
}  // namespace

void setLanguage(Language l) {
    g_language = l;
    setDecimalComma(l == Language::Turkish);
}
Language language() { return g_language; }
const wchar_t* tr(S id, Language l) { return id < S::Count ? kStrings[static_cast<size_t>(id)].text[static_cast<int>(l)] : L""; }
const wchar_t* tr(S id) { return tr(id, g_language); }
std::wstring format(const wchar_t* p, std::initializer_list<std::wstring_view> args) { return formatImpl(p, args); }
std::wstring Text::str() const { return id == S::Count ? std::wstring() : formatImpl(tr(id), args); }

}  // namespace atlas
