#include "vdf.h"

#include "text.h"

namespace dilim {
namespace {
// Reads a quoted token starting at text[i] == '"'. Leaves i after the quote.
bool quoted(std::string_view text, size_t& i, std::string& out) {
    out.clear();
    for (++i; i < text.size(); ++i) {
        char c = text[i];
        if (c == '"') {
            ++i;
            return true;
        }
        if (c == '\\' && i + 1 < text.size()) {
            c = text[++i];
            if (c == 'n') c = '\n';
            else if (c == 't') c = '\t';
            else if (c == 'u' && i + 4 < text.size()) {
                const std::string hex(text.substr(i + 1, 4));
                const wchar_t w = static_cast<wchar_t>(strtoul(hex.c_str(), nullptr, 16));
                appendWtf8(out, {&w, 1});
                i += 4;
                continue;
            }
        }
        out += c;
    }
    return false;
}
}  // namespace

void readVdf(std::string_view text, const std::function<void(const std::vector<std::string>&, const std::string&)>& visit) {
    std::vector<std::string> path;
    std::string pending, token;
    bool havePending = false;
    for (size_t i = 0; i < text.size();) {
        const char c = text[i];
        if (c == '"') {
            if (!quoted(text, i, token)) return;
            if (havePending) {
                path.push_back(pending);
                visit(path, token);
                path.pop_back();
                havePending = false;
            } else {
                pending = token;
                havePending = true;
            }
        } else if (c == '{') {
            if (!havePending || path.size() > 64) return;
            path.push_back(pending);
            havePending = false;
            ++i;
        } else if (c == '}') {
            if (path.empty()) return;
            path.pop_back();
            ++i;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') ++i;
        } else {
            ++i;
        }
    }
}

std::string jsonString(std::string_view text, std::string_view key) {
    std::string token;
    for (size_t i = 0; i < text.size();) {
        if (text[i] != '"') {
            ++i;
            continue;
        }
        if (!quoted(text, i, token)) return {};
        if (token != key) continue;
        size_t j = i;
        while (j < text.size() && (text[j] == ' ' || text[j] == '\t' || text[j] == '\r' || text[j] == '\n')) ++j;
        if (j >= text.size() || text[j] != ':') continue;
        for (++j; j < text.size() && (text[j] == ' ' || text[j] == '\t');) ++j;
        if (j < text.size() && text[j] == '"' && quoted(text, j, token)) return token;
    }
    return {};
}

}  // namespace dilim
