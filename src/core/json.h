// A small JSON value, just enough for the MCP server.
#pragma once
#include <optional>

#include "common.h"

namespace dilim {

class Json {
public:
    enum class Type : uint8_t { Null, Bool, Number, String, Array, Object };
    using Member = std::pair<std::string, Json>;

    Json() = default;
    Json(bool v) : type_(Type::Bool), flag_(v) {}
    Json(int v) : Json(int64_t(v)) {}
    Json(uint32_t v) : Json(uint64_t(v)) {}
    Json(int64_t v) : type_(Type::Number), text_(std::to_string(v)) {}
    Json(uint64_t v) : type_(Type::Number), text_(std::to_string(v)) {}
    Json(const char* v) : type_(Type::String), text_(v) {}
    Json(std::string v) : type_(Type::String), text_(std::move(v)) {}
    Json(std::wstring_view v);  // lone surrogates in file names survive
    Json(const std::wstring& v) : Json(std::wstring_view(v)) {}
    static Json array() { return Json(Type::Array); }
    static Json object() { return Json(Type::Object); }
    static Json object(std::initializer_list<Member> members);

    Type type() const { return type_; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }
    bool isString() const { return type_ == Type::String; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isBool() const { return type_ == Type::Bool; }

    bool flag() const { return flag_; }
    double number() const;
    const std::string& string() const { return text_; }
    std::wstring wide() const;
    const std::vector<Json>& items() const { return items_; }
    const Json* find(std::string_view key) const;  // null when absent

    void add(Json v) { items_.push_back(std::move(v)); }
    void set(std::string key, Json v);

    std::string write() const;  // one line
    // Empty when the text is not one complete, valid JSON value.
    static std::optional<Json> parse(std::string_view text);

private:
    explicit Json(Type t) : type_(t) {}
    void write(std::string& out) const;
    friend struct JsonParser;

    Type type_ = Type::Null;
    bool flag_ = false;
    std::string text_;  // strings, and numbers exactly as written
    std::vector<Json> items_;
    std::vector<std::string> keys_;  // objects: parallel to items_
};

}  // namespace dilim
