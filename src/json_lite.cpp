#include "json_lite.hpp"
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace tank {
namespace {

void appendUtf8(std::string &out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(char(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(char(0xC0u | (cp >> 6)));
        out.push_back(char(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(char(0xE0u | (cp >> 12)));
        out.push_back(char(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(char(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(char(0xF0u | (cp >> 18)));
        out.push_back(char(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(char(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(char(0x80u | (cp & 0x3Fu)));
    }
}

class Parser {
  public:
    Parser(std::string_view s, int depthLimit) : src(s), maxDepth(depthLimit) {}

    bool parse(JsonValue &out, std::string &err) {
        skipWs();
        if (!parseValue(out, 0)) {
            err = error.empty() ? "invalid JSON" : error;
            return false;
        }
        skipWs();
        if (pos != src.size()) {
            err = "unexpected trailing characters";
            return false;
        }
        return true;
    }

  private:
    std::string_view src;
    size_t pos = 0;
    int maxDepth = 16;
    std::string error;

    bool fail(std::string msg) {
        if (error.empty())
            error = std::move(msg);
        return false;
    }

    void skipWs() {
        while (pos < src.size()) {
            char c = src[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
                pos++;
            else
                break;
        }
    }

    bool parseValue(JsonValue &out, int depth) {
        if (depth > maxDepth)
            return fail("JSON nesting limit exceeded");
        skipWs();
        if (pos >= src.size())
            return fail("unexpected end of JSON");
        char c = src[pos];
        if (c == '{')
            return parseObject(out, depth + 1);
        if (c == '[')
            return parseArray(out, depth + 1);
        if (c == '"') {
            std::string s;
            if (!parseString(s))
                return false;
            out = JsonValue(std::move(s));
            return true;
        }
        if (c == 't')
            return parseLiteral("true", JsonValue(true), out);
        if (c == 'f')
            return parseLiteral("false", JsonValue(false), out);
        if (c == 'n')
            return parseLiteral("null", JsonValue(nullptr), out);
        if (c == '-' || (c >= '0' && c <= '9'))
            return parseNumber(out);
        return fail("unexpected token in JSON");
    }

    bool parseLiteral(std::string_view lit, JsonValue val, JsonValue &out) {
        if (src.substr(pos, lit.size()) != lit)
            return fail("invalid literal");
        pos += lit.size();
        out = std::move(val);
        return true;
    }

    bool parseHex4(uint32_t &out) {
        if (pos + 4 > src.size())
            return fail("incomplete unicode escape");
        uint32_t v = 0;
        for (int i = 0; i < 4; i++) {
            char c = src[pos++];
            v <<= 4;
            if (c >= '0' && c <= '9')
                v |= uint32_t(c - '0');
            else if (c >= 'a' && c <= 'f')
                v |= uint32_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                v |= uint32_t(c - 'A' + 10);
            else
                return fail("invalid hex digit in unicode escape");
        }
        out = v;
        return true;
    }

    bool parseString(std::string &out) {
        if (pos >= src.size() || src[pos] != '"')
            return fail("expected string");
        pos++;
        out.clear();
        while (pos < src.size()) {
            unsigned char c = static_cast<unsigned char>(src[pos++]);
            if (c == '"')
                return true;
            if (c < 0x20u)
                return fail("unescaped control character in string");
            if (c != '\\') {
                out.push_back(char(c));
                continue;
            }
            if (pos >= src.size())
                return fail("unterminated escape sequence");
            char esc = src[pos++];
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
                if (!parseHex4(cp))
                    return false;
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    if (pos + 2 > src.size() || src[pos] != '\\' || src[pos + 1] != 'u')
                        return fail("unpaired high surrogate");
                    pos += 2;
                    uint32_t low = 0;
                    if (!parseHex4(low))
                        return false;
                    if (low < 0xDC00u || low > 0xDFFFu)
                        return fail("invalid low surrogate");
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                    return fail("unexpected low surrogate");
                }
                appendUtf8(out, cp);
                break;
            }
            default:
                return fail("unknown escape sequence");
            }
        }
        return fail("unterminated string");
    }

    bool parseNumber(JsonValue &out) {
        size_t start = pos;
        if (src[pos] == '-')
            pos++;
        if (pos >= src.size())
            return fail("incomplete number");
        if (src[pos] == '0') {
            pos++;
        } else if (src[pos] >= '1' && src[pos] <= '9') {
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9')
                pos++;
        } else {
            return fail("invalid number");
        }
        if (pos < src.size() && src[pos] == '.') {
            pos++;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                return fail("invalid fractional number");
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9')
                pos++;
        }
        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
            pos++;
            if (pos < src.size() && (src[pos] == '+' || src[pos] == '-'))
                pos++;
            if (pos >= src.size() || src[pos] < '0' || src[pos] > '9')
                return fail("invalid exponent in number");
            while (pos < src.size() && src[pos] >= '0' && src[pos] <= '9')
                pos++;
        }
        double val = 0.0;
        auto res = std::from_chars(src.data() + start, src.data() + pos, val);
        if (res.ec != std::errc{} || res.ptr != src.data() + pos || !std::isfinite(val))
            return fail("number out of range");
        out = JsonValue(val);
        return true;
    }

    bool parseArray(JsonValue &out, int depth) {
        pos++; // '['
        JsonValue::Array arr;
        skipWs();
        if (pos < src.size() && src[pos] == ']') {
            pos++;
            out = JsonValue(std::move(arr));
            return true;
        }
        while (true) {
            JsonValue elem;
            if (!parseValue(elem, depth))
                return false;
            arr.push_back(std::move(elem));
            skipWs();
            if (pos >= src.size())
                return fail("unterminated array");
            if (src[pos] == ']') {
                pos++;
                out = JsonValue(std::move(arr));
                return true;
            }
            if (src[pos] != ',')
                return fail("expected ',' or ']' in array");
            pos++;
        }
    }

    bool parseObject(JsonValue &out, int depth) {
        pos++; // '{'
        JsonValue::Object obj;
        skipWs();
        if (pos < src.size() && src[pos] == '}') {
            pos++;
            out = JsonValue(std::move(obj));
            return true;
        }
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key))
                return false;
            skipWs();
            if (pos >= src.size() || src[pos] != ':')
                return fail("expected ':' after object key");
            pos++;
            JsonValue val;
            if (!parseValue(val, depth))
                return false;
            bool replaced = false;
            for (auto &kv : obj) {
                if (kv.first == key) {
                    kv.second = std::move(val);
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
                obj.emplace_back(std::move(key), std::move(val));
            skipWs();
            if (pos >= src.size())
                return fail("unterminated object");
            if (src[pos] == '}') {
                pos++;
                out = JsonValue(std::move(obj));
                return true;
            }
            if (src[pos] != ',')
                return fail("expected ',' or '}' in object");
            pos++;
        }
    }
};

void writeEscaped(std::string &out, std::string_view s) {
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
            if (c < 0x20u) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", unsigned(c));
                out += buf;
            } else {
                out.push_back(char(c));
            }
            break;
        }
    }
    out.push_back('"');
}

void writeValue(std::string &out, const JsonValue &v) {
    if (v.isNull()) {
        out += "null";
    } else if (v.isBool()) {
        out += v.asBool() ? "true" : "false";
    } else if (v.isNumber()) {
        double n = v.asNumber();
        if (!std::isfinite(n)) {
            out += "null";
            return;
        }
        if (n == 0.0)
            n = 0.0; // avoid -0
        double rounded = std::trunc(n);
        if (n == rounded && std::abs(n) <= 9007199254740992.0) {
            char buf[32];
            auto res = std::to_chars(buf, buf + sizeof(buf), static_cast<int64_t>(rounded));
            out.append(buf, res.ptr);
        } else {
            char buf[64];
            auto res = std::to_chars(buf, buf + sizeof(buf), n, std::chars_format::general, 6);
            out.append(buf, res.ptr);
        }
    } else if (v.isString()) {
        writeEscaped(out, v.asString());
    } else if (v.isArray()) {
        out.push_back('[');
        const auto &arr = v.asArray();
        for (size_t i = 0; i < arr.size(); i++) {
            if (i)
                out.push_back(',');
            writeValue(out, arr[i]);
        }
        out.push_back(']');
    } else if (v.isObject()) {
        out.push_back('{');
        const auto &obj = v.asObject();
        for (size_t i = 0; i < obj.size(); i++) {
            if (i)
                out.push_back(',');
            writeEscaped(out, obj[i].first);
            out.push_back(':');
            writeValue(out, obj[i].second);
        }
        out.push_back('}');
    }
}

} // namespace

bool parseJson(std::string_view input, JsonValue &out, std::string &error, int maxDepth) {
    Parser parser(input, maxDepth);
    return parser.parse(out, error);
}

std::string serializeJson(const JsonValue &value) {
    std::string out;
    out.reserve(128);
    writeValue(out, value);
    return out;
}

} // namespace tank
