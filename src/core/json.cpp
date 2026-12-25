#include "json.h"

#include <algorithm>

#include "text.h"

namespace dilim {

Json::Json(std::wstring_view v) : type_(Type::String), text_(toWtf8(v)) {}
Json Json::object(std::initializer_list<Member> members) {
    Json o(Type::Object);
    for (const auto& [k, v] : members) o.keys_.push_back(k), o.items_.push_back(v);
    return o;
}
double Json::number() const { return strtod(text_.c_str(), nullptr); }
std::wstring Json::wide() const { return toWide(text_); }
const Json* Json::find(std::string_view key) const {
    for (size_t i = 0; i < keys_.size(); ++i)
        if (keys_[i] == key) return &items_[i];
    return nullptr;
}
void Json::set(std::string key, Json v) {
    for (size_t i = 0; i < keys_.size(); ++i)
        if (keys_[i] == key) return void(items_[i] = std::move(v));
    keys_.push_back(std::move(key));
    items_.push_back(std::move(v));
}

static void writeString(std::string& out, std::string_view s) {
    out += '"';
    char hex[8];
    for (size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c == '"' || c == '\\') out += '\\', out += char(c);
        else if (c == '\n') out += "\\n";
        else if (c < 0x20) sprintf_s(hex, "\\u%04x", c), out += hex;
        else if (c == 0xED && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) >= 0xA0) {
            // Half of a surrogate pair: not valid UTF-8, so it is escaped.
            sprintf_s(hex, "\\u%04x", 0xD000 | ((s[i + 1] & 0x3F) << 6) | (s[i + 2] & 0x3F));
            out += hex;
            i += 2;
        } else out += char(c);
    }
    out += '"';
}
void Json::write(std::string& out) const {
    switch (type_) {
    case Type::Null: out += "null"; break;
    case Type::Bool: out += flag_ ? "true" : "false"; break;
    case Type::Number: out += text_; break;
    case Type::String: writeString(out, text_); break;
    case Type::Array:
    case Type::Object: {
        const bool object = type_ == Type::Object;
        out += object ? '{' : '[';
        for (size_t i = 0; i < items_.size(); ++i) {
            if (i) out += ',';
            if (object) writeString(out, keys_[i]), out += ':';
            items_[i].write(out);
        }
        out += object ? '}' : ']';
        break;
    }
    }
}
std::string Json::write() const {
    std::string out;
    write(out);
    return out;
}

struct JsonParser {
    std::string_view s;
    size_t at = 0;

    void space() {
        while (at < s.size() && (s[at] == ' ' || s[at] == '\t' || s[at] == '\n' || s[at] == '\r')) ++at;
    }
    bool take(char c) {
        space();
        if (at >= s.size() || s[at] != c) return false;
        ++at;
        return true;
    }
    bool word(std::string_view w) {
        if (s.substr(at, w.size()) != w) return false;
        at += w.size();
        return true;
    }
    bool digits() {
        const size_t from = at;
        while (at < s.size() && s[at] >= '0' && s[at] <= '9') ++at;
        return at > from;
    }
    bool unit(wchar_t& out) {
        if (s.size() - at < 4) return false;
        unsigned v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s[at++];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v * 16 + unsigned(d);
        }
        out = wchar_t(v);
        return true;
    }
    bool string(std::string& out) {
        if (!take('"')) return false;
        std::wstring escaped;  // neighbouring \u escapes belong together
        const auto flush = [&] {
            appendWtf8(out, escaped);
            escaped.clear();
        };
        while (at < s.size()) {
            const char c = s[at++];
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c == '"') return flush(), true;
            if (c != '\\') {
                flush();
                out += c;
                continue;
            }
            if (at >= s.size()) return false;
            const char e = s[at++];
            if (e == 'u') {
                wchar_t u;
                if (!unit(u)) return false;
                escaped += u;
                continue;
            }
            flush();
            constexpr std::string_view from = "\"\\/bfnrt", to = "\"\\/\b\f\n\r\t";
            const size_t i = from.find(e);
            if (i == from.npos) return false;
            out += to[i];
        }
        return false;
    }
    bool value(Json& out, int depth) {
        if (depth > 60) return false;
        space();
        if (at >= s.size()) return false;
        const char c = s[at];
        if (c == '"') return out.type_ = Json::Type::String, string(out.text_);
        if (c == '{' || c == '[') {
            const bool object = c == '{';
            const char end = object ? '}' : ']';
            out.type_ = object ? Json::Type::Object : Json::Type::Array;
            ++at;
            if (take(end)) return true;
            do {
                if (object) {
                    std::string key;
                    if (!string(key) || !take(':')) return false;
                    out.keys_.push_back(std::move(key));
                }
                if (!value(out.items_.emplace_back(), depth + 1)) return false;
            } while (take(','));
            return take(end);
        }
        if (word("true")) return out = Json(true), true;
        if (word("false")) return out = Json(false), true;
        if (word("null")) return true;
        const size_t from = at;
        if (s[at] == '-') ++at;
        const size_t first = at;
        if (!digits() || (s[first] == '0' && at - first > 1)) return false;
        if (at < s.size() && s[at] == '.' && (++at, !digits())) return false;
        if (at < s.size() && (s[at] == 'e' || s[at] == 'E')) {
            ++at;
            if (at < s.size() && (s[at] == '+' || s[at] == '-')) ++at;
            if (!digits()) return false;
        }
        out.type_ = Json::Type::Number;
        out.text_ = s.substr(from, at - from);
        return true;
    }
};

std::optional<Json> Json::parse(std::string_view text) {
    JsonParser p{text};
    Json v;
    if (!p.value(v, 0)) return {};
    p.space();
    if (p.at != text.size()) return {};
    return v;
}

}  // namespace dilim
