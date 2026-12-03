#include "Json.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>

namespace cf {

const Json& Json::operator[](const std::string& key) const {
    static const Json nullJson;
    auto it = object_.find(key);
    return it == object_.end() ? nullJson : it->second;
}
const Json& Json::at(size_t i) const {
    static const Json nullJson;
    return i < array_.size() ? array_[i] : nullJson;
}

static void escapeString(const std::string& s, std::string& out) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(char(c));
                }
        }
    }
    out.push_back('"');
}

static void writeNumber(double v, std::string& out) {
    if (!std::isfinite(v)) v = 0.0;
    char buf[64];
    if (v == std::floor(v) && std::fabs(v) < 1e15)
        std::snprintf(buf, sizeof(buf), "%.0f", v);
    else
        std::snprintf(buf, sizeof(buf), "%.9g", v);
    out += buf;
}

void Json::dumpTo(std::string& out, int indent, int depth) const {
    switch (type_) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += bool_ ? "true" : "false"; break;
        case Type::Number: writeNumber(number_, out); break;
        case Type::String: escapeString(string_, out); break;
        case Type::Array: {
            out.push_back('[');
            bool first = true;
            for (const auto& v : array_) {
                if (!first) out.push_back(',');
                first = false;
                if (indent >= 0) {
                    out.push_back('\n');
                    out.append(size_t(indent) * size_t(depth + 1), ' ');
                }
                v.dumpTo(out, indent, depth + 1);
            }
            if (!array_.empty() && indent >= 0) {
                out.push_back('\n');
                out.append(size_t(indent) * size_t(depth), ' ');
            }
            out.push_back(']');
            break;
        }
        case Type::Object: {
            out.push_back('{');
            bool first = true;
            for (const auto& kv : object_) {
                if (!first) out.push_back(',');
                first = false;
                if (indent >= 0) {
                    out.push_back('\n');
                    out.append(size_t(indent) * size_t(depth + 1), ' ');
                }
                escapeString(kv.first, out);
                out.push_back(':');
                if (indent >= 0) out.push_back(' ');
                kv.second.dumpTo(out, indent, depth + 1);
            }
            if (!object_.empty() && indent >= 0) {
                out.push_back('\n');
                out.append(size_t(indent) * size_t(depth), ' ');
            }
            out.push_back('}');
            break;
        }
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

class JsonParser {
public:
    JsonParser(const std::string& t, std::string& e) : text_(t), error_(e) {}

    bool run(Json& out) {
        skipWs();
        if (!parseValue(out, 0)) return false;
        skipWs();
        if (pos_ != text_.size()) return fail("trailing characters");
        return true;
    }

private:
    bool fail(const std::string& msg) {
        error_ = msg + " at offset " + std::to_string(pos_);
        return false;
    }
    void skipWs() {
        while (pos_ < text_.size()) {
            char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }
    bool literal(const char* s) {
        size_t n = std::char_traits<char>::length(s);
        if (text_.compare(pos_, n, s) != 0) return false;
        pos_ += n;
        return true;
    }
    bool parseString(std::string& out) {
        if (pos_ >= text_.size() || text_[pos_] != '"') return fail("expected string");
        ++pos_;
        out.clear();
        while (pos_ < text_.size()) {
            char c = text_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= text_.size()) return fail("bad escape");
                char e = text_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > text_.size()) return fail("bad unicode escape");
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            char h = text_[pos_++];
                            code <<= 4;
                            if (h >= '0' && h <= '9') code |= unsigned(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= unsigned(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= unsigned(h - 'A' + 10);
                            else return fail("bad unicode digit");
                        }
                        if (code < 0x80) out.push_back(char(code));
                        else if (code < 0x800) {
                            out.push_back(char(0xC0 | (code >> 6)));
                            out.push_back(char(0x80 | (code & 0x3F)));
                        } else {
                            out.push_back(char(0xE0 | (code >> 12)));
                            out.push_back(char(0x80 | ((code >> 6) & 0x3F)));
                            out.push_back(char(0x80 | (code & 0x3F)));
                        }
                        break;
                    }
                    default: return fail("unknown escape");
                }
            } else {
                out.push_back(c);
            }
            if (out.size() > 4 * 1024 * 1024) return fail("string too long");
        }
        return fail("unterminated string");
    }
    bool parseNumber(Json& out) {
        size_t start = pos_;
        if (pos_ < text_.size() && (text_[pos_] == '-' || text_[pos_] == '+')) ++pos_;
        bool digits = false;
        while (pos_ < text_.size() && std::isdigit((unsigned char)text_[pos_])) { ++pos_; digits = true; }
        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            while (pos_ < text_.size() && std::isdigit((unsigned char)text_[pos_])) { ++pos_; digits = true; }
        }
        if (digits && pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '-' || text_[pos_] == '+')) ++pos_;
            while (pos_ < text_.size() && std::isdigit((unsigned char)text_[pos_])) ++pos_;
        }
        if (!digits) return fail("bad number");
        out = Json::number(std::strtod(text_.substr(start, pos_ - start).c_str(), nullptr));
        return true;
    }
    bool parseValue(Json& out, int depth) {
        if (depth > 64) return fail("nesting too deep");
        skipWs();
        if (pos_ >= text_.size()) return fail("unexpected end");
        char c = text_[pos_];
        if (c == '{') {
            ++pos_;
            out = Json::makeObject();
            skipWs();
            if (pos_ < text_.size() && text_[pos_] == '}') { ++pos_; return true; }
            while (true) {
                skipWs();
                std::string key;
                if (!parseString(key)) return false;
                skipWs();
                if (pos_ >= text_.size() || text_[pos_] != ':') return fail("expected ':'");
                ++pos_;
                Json v;
                if (!parseValue(v, depth + 1)) return false;
                out.set(key, std::move(v));
                skipWs();
                if (pos_ >= text_.size()) return fail("unterminated object");
                if (text_[pos_] == ',') { ++pos_; continue; }
                if (text_[pos_] == '}') { ++pos_; return true; }
                return fail("expected ',' or '}'");
            }
        }
        if (c == '[') {
            ++pos_;
            out = Json::makeArray();
            skipWs();
            if (pos_ < text_.size() && text_[pos_] == ']') { ++pos_; return true; }
            while (true) {
                Json v;
                if (!parseValue(v, depth + 1)) return false;
                out.push(std::move(v));
                skipWs();
                if (pos_ >= text_.size()) return fail("unterminated array");
                if (text_[pos_] == ',') { ++pos_; continue; }
                if (text_[pos_] == ']') { ++pos_; return true; }
                return fail("expected ',' or ']'");
            }
        }
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = Json::string(std::move(s));
            return true;
        }
        if (literal("true")) { out = Json::boolean(true); return true; }
        if (literal("false")) { out = Json::boolean(false); return true; }
        if (literal("null")) { out = Json(); return true; }
        return parseNumber(out);
    }

    const std::string& text_;
    std::string& error_;
    size_t pos_ = 0;
};

bool Json::parse(const std::string& text, Json& out, std::string& error) {
    error.clear();
    if (text.size() > 32 * 1024 * 1024) { error = "document too large"; return false; }
    JsonParser p(text, error);
    out = Json();
    return p.run(out);
}

} // namespace cf
