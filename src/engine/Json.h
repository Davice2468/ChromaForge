// ChromaForge - minimal JSON reader/writer (no external dependencies)
#pragma once

#include <map>
#include <string>
#include <vector>

namespace cf {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    static Json makeObject() { Json j; j.type_ = Type::Object; return j; }
    static Json makeArray() { Json j; j.type_ = Type::Array; return j; }
    static Json string(std::string s) { Json j; j.type_ = Type::String; j.string_ = std::move(s); return j; }
    static Json number(double v) { Json j; j.type_ = Type::Number; j.number_ = v; return j; }
    static Json boolean(bool v) { Json j; j.type_ = Type::Bool; j.bool_ = v; return j; }

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isObject() const { return type_ == Type::Object; }
    bool isArray() const { return type_ == Type::Array; }
    bool isString() const { return type_ == Type::String; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isBool() const { return type_ == Type::Bool; }

    void set(const std::string& key, Json value) { type_ = Type::Object; object_[key] = std::move(value); }
    void push(Json value) { type_ = Type::Array; array_.push_back(std::move(value)); }

    const Json& operator[](const std::string& key) const;
    const Json& at(size_t i) const;
    size_t size() const { return type_ == Type::Array ? array_.size() : object_.size(); }
    const std::map<std::string, Json>& object() const { return object_; }
    const std::vector<Json>& array() const { return array_; }

    std::string asString(const std::string& fallback = {}) const { return type_ == Type::String ? string_ : fallback; }
    double asNumber(double fallback = 0.0) const { return type_ == Type::Number ? number_ : fallback; }
    int asInt(int fallback = 0) const { return type_ == Type::Number ? int(number_) : fallback; }
    bool asBool(bool fallback = false) const { return type_ == Type::Bool ? bool_ : fallback; }

    std::string dump(int indent = -1) const;
    static bool parse(const std::string& text, Json& out, std::string& error);

private:
    void dumpTo(std::string& out, int indent, int depth) const;

    Type type_ = Type::Null;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Json> array_;
    std::map<std::string, Json> object_;
};

} // namespace cf
