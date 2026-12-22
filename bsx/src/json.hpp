// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The one JSON reader and writer of BSX: the loader's plugin settings and the
// overlay's custom UI use it. Bounded in size, depth and value count.
namespace bsx::json {

// Bounded JSON value DOM (no external JSON dependency).
struct JsonValue {
    enum class Type : uint8_t { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool bool_val = false;
    double num_val = 0.0;
    std::string str_val;
    std::vector<JsonValue> arr_val;
    std::vector<std::pair<std::string, JsonValue>> obj_val;

    static JsonValue make_null() { return {}; }
    static JsonValue make_bool(bool b) {
        JsonValue v;
        v.type = Type::Bool;
        v.bool_val = b;
        return v;
    }
    static JsonValue make_number(double d) {
        JsonValue v;
        v.type = Type::Number;
        v.num_val = d;
        return v;
    }
    static JsonValue make_string(std::string s) {
        JsonValue v;
        v.type = Type::String;
        v.str_val = std::move(s);
        return v;
    }
    static JsonValue make_array() {
        JsonValue v;
        v.type = Type::Array;
        return v;
    }
    static JsonValue make_object() {
        JsonValue v;
        v.type = Type::Object;
        return v;
    }

    bool is_null() const noexcept { return type == Type::Null; }
    bool is_bool() const noexcept { return type == Type::Bool; }
    bool is_number() const noexcept { return type == Type::Number; }
    bool is_string() const noexcept { return type == Type::String; }
    bool is_array() const noexcept { return type == Type::Array; }
    bool is_object() const noexcept { return type == Type::Object; }

    const JsonValue* find(std::string_view key) const noexcept;
    JsonValue* find_mut(std::string_view key) noexcept;
    void set(std::string key, JsonValue value);
    bool as_bool(bool fallback = false) const noexcept;
    double as_number(double fallback = 0.0) const noexcept;
    std::string as_string(std::string_view fallback = "") const;
    bool truthy() const noexcept;
};

inline bool parse_json(std::string_view input, JsonValue& out, std::string& err,
                       size_t max_bytes = 256u * 1024u, size_t max_depth = 32, size_t max_nodes = 8192);
inline std::string escape_json_string(std::string_view s);
inline std::string serialize_json(const JsonValue& v);

namespace detail {
// Strict bounded recursive-descent RFC 8259 JSON parser.
struct JsonParser {
    std::string_view src;
    size_t pos = 0;
    size_t max_depth = 32;
    size_t max_nodes = 8192;
    size_t node_count = 0;
    std::string err;

    void skip_ws() noexcept {
        while (pos < src.size()) {
            const char c = src[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos;
            else break;
        }
    }

    bool fail(const std::string& msg) {
        if (err.empty()) err = msg + " at byte " + std::to_string(pos);
        return false;
    }

    bool append_utf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0x10FFFFu) {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            return fail("invalid unicode codepoint");
        }
        return true;
    }

    bool parse_hex4(uint32_t& out) {
        if (pos + 4 > src.size()) return fail("truncated unicode escape");
        uint32_t v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src[pos++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + (c - 'a'));
            else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + (c - 'A'));
            else return fail("invalid hex digit in unicode escape");
        }
        out = v;
        return true;
    }

    bool parse_string(std::string& out) {
        if (pos >= src.size() || src[pos] != '"') return fail("expected '\"'");
        ++pos;
        out.clear();
        while (pos < src.size()) {
            const unsigned char c = static_cast<unsigned char>(src[pos++]);
            if (c == '"') return true;
            if (c < 0x20u) return fail("unescaped control character in string");
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos >= src.size()) return fail("truncated string escape");
            const char esc = src[pos++];
            switch (esc) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                uint32_t cp = 0;
                if (!parse_hex4(cp)) return false;
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    if (pos + 2 > src.size() || src[pos] != '\\' || src[pos + 1] != 'u') {
                        return fail("expected low surrogate after high surrogate");
                    }
                    pos += 2;
                    uint32_t low = 0;
                    if (!parse_hex4(low) || low < 0xDC00u || low > 0xDFFFu) {
                        return fail("invalid low surrogate");
                    }
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                    return fail("unexpected lone low surrogate");
                }
                if (!append_utf8(out, cp)) return false;
                break;
            }
            default:
                return fail("invalid escape sequence");
            }
        }
        return fail("unterminated string");
    }

    bool parse_number(JsonValue& out) {
        const size_t start = pos;
        if (pos < src.size() && src[pos] == '-') ++pos;
        if (pos >= src.size()) return fail("invalid number");
        if (src[pos] == '0') {
            ++pos;
            if (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') {
                return fail("leading zero in number");
            }
        } else if (src[pos] >= '1' && src[pos] <= '9') {
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        } else {
            return fail("invalid number");
        }
        if (pos < src.size() && src[pos] == '.') {
            ++pos;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') {
                return fail("expected digit after decimal point");
            }
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        }
        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
            ++pos;
            if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9') {
                return fail("expected digit in exponent");
            }
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9') ++pos;
        }
        const std::string token(src.substr(start, pos - start));
        char* end_ptr = nullptr;
        const double val = std::strtod(token.c_str(), &end_ptr);
        if (!end_ptr || static_cast<size_t>(end_ptr - token.c_str()) != token.size() || !std::isfinite(val)) {
            return fail("number out of range");
        }
        out = JsonValue::make_number(val);
        return true;
    }

    bool parse_value(JsonValue& out, size_t depth) {
        if (depth > max_depth) return fail("JSON nesting depth limit exceeded");
        if (++node_count > max_nodes) return fail("JSON value count limit exceeded");
        skip_ws();
        if (pos >= src.size()) return fail("unexpected end of JSON");
        const char c = src[pos];
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out = JsonValue::make_string(std::move(s));
            return true;
        }
        if (c == '{') {
            ++pos;
            out = JsonValue::make_object();
            skip_ws();
            if (pos < src.size() && src[pos] == '}') {
                ++pos;
                return true;
            }
            while (true) {
                skip_ws();
                std::string key;
                if (!parse_string(key)) return false;
                skip_ws();
                if (pos >= src.size() || src[pos] != ':') return fail("expected ':' after object key");
                ++pos;
                JsonValue val;
                if (!parse_value(val, depth + 1)) return false;
                out.set(std::move(key), std::move(val));
                skip_ws();
                if (pos >= src.size()) return fail("unterminated object");
                if (src[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (src[pos] == '}') {
                    ++pos;
                    return true;
                }
                return fail("expected ',' or '}' in object");
            }
        }
        if (c == '[') {
            ++pos;
            out = JsonValue::make_array();
            skip_ws();
            if (pos < src.size() && src[pos] == ']') {
                ++pos;
                return true;
            }
            while (true) {
                JsonValue elem;
                if (!parse_value(elem, depth + 1)) return false;
                out.arr_val.push_back(std::move(elem));
                skip_ws();
                if (pos >= src.size()) return fail("unterminated array");
                if (src[pos] == ',') {
                    ++pos;
                    continue;
                }
                if (src[pos] == ']') {
                    ++pos;
                    return true;
                }
                return fail("expected ',' or ']' in array");
            }
        }
        if (c == 't' && src.substr(pos, 4) == "true") {
            pos += 4;
            out = JsonValue::make_bool(true);
            return true;
        }
        if (c == 'f' && src.substr(pos, 5) == "false") {
            pos += 5;
            out = JsonValue::make_bool(false);
            return true;
        }
        if (c == 'n' && src.substr(pos, 4) == "null") {
            pos += 4;
            out = JsonValue::make_null();
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number(out);
        }
        return fail("unexpected token");
    }
};

inline void serialize_into(const JsonValue& v, std::string& out) {
    switch (v.type) {
    case JsonValue::Type::Null:
        out += "null";
        break;
    case JsonValue::Type::Bool:
        out += v.bool_val ? "true" : "false";
        break;
    case JsonValue::Type::Number: {
        if (!std::isfinite(v.num_val)) {
            out += "0";
            break;
        }
        const double rounded = std::round(v.num_val);
        if (std::fabs(v.num_val - rounded) < 1e-9 && std::fabs(rounded) < 9007199254740992.0) {
            char buf[32]{};
            std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(rounded));
            out += buf;
        } else {
            char buf[64]{};
            std::snprintf(buf, sizeof buf, "%.6g", v.num_val);
            out += buf;
        }
        break;
    }
    case JsonValue::Type::String:
        out.push_back('"');
        out += escape_json_string(v.str_val);
        out.push_back('"');
        break;
    case JsonValue::Type::Array:
        out.push_back('[');
        for (size_t i = 0; i < v.arr_val.size(); ++i) {
            if (i > 0) out.push_back(',');
            serialize_into(v.arr_val[i], out);
        }
        out.push_back(']');
        break;
    case JsonValue::Type::Object:
        out.push_back('{');
        for (size_t i = 0; i < v.obj_val.size(); ++i) {
            if (i > 0) out.push_back(',');
            out.push_back('"');
            out += escape_json_string(v.obj_val[i].first);
            out += "\":";
            serialize_into(v.obj_val[i].second, out);
        }
        out.push_back('}');
        break;
    }
}

} // namespace detail

inline const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    if (type != Type::Object) return nullptr;
    for (const auto& [k, v] : obj_val) {
        if (k == key) return &v;
    }
    return nullptr;
}

inline JsonValue* JsonValue::find_mut(std::string_view key) noexcept {
    if (type != Type::Object) return nullptr;
    for (auto& [k, v] : obj_val) {
        if (k == key) return &v;
    }
    return nullptr;
}

inline void JsonValue::set(std::string key, JsonValue value) {
    if (type != Type::Object) {
        type = Type::Object;
        obj_val.clear();
    }
    for (auto& [k, v] : obj_val) {
        if (k == key) {
            v = std::move(value);
            return;
        }
    }
    obj_val.emplace_back(std::move(key), std::move(value));
}

inline bool JsonValue::as_bool(bool fallback) const noexcept {
    if (type == Type::Bool) return bool_val;
    if (type == Type::Number) return num_val != 0.0;
    return fallback;
}

inline double JsonValue::as_number(double fallback) const noexcept {
    if (type == Type::Number) return num_val;
    if (type == Type::Bool) return bool_val ? 1.0 : 0.0;
    return fallback;
}

inline std::string JsonValue::as_string(std::string_view fallback) const {
    if (type == Type::String) return str_val;
    return std::string(fallback);
}

inline bool JsonValue::truthy() const noexcept {
    switch (type) {
    case Type::Null: return false;
    case Type::Bool: return bool_val;
    case Type::Number: return std::isfinite(num_val) && num_val != 0.0;
    case Type::String: return !str_val.empty();
    case Type::Array: return !arr_val.empty();
    case Type::Object: return !obj_val.empty();
    default: return false;
    }
}

inline bool parse_json(std::string_view input, JsonValue& out, std::string& err,
                       size_t max_bytes, size_t max_depth, size_t max_nodes) {
    err.clear();
    if (input.size() > max_bytes) {
        err = "JSON input exceeds byte limit";
        return false;
    }
    detail::JsonParser p{input, 0, max_depth, max_nodes, 0, {}};
    if (!p.parse_value(out, 0)) {
        err = p.err;
        return false;
    }
    p.skip_ws();
    if (p.pos != input.size()) {
        err = "unexpected trailing characters after JSON at byte " + std::to_string(p.pos);
        return false;
    }
    return true;
}

inline std::string escape_json_string(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8);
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
            if (c < 0x20u) {
                char buf[8]{};
                std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

inline std::string serialize_json(const JsonValue& v) {
    std::string out;
    out.reserve(128);
    detail::serialize_into(v, out);
    return out;
}

} // namespace bsx::json
