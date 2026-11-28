#include "Core/Json.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace gg {

namespace {

class JsonParser {
public:
    explicit JsonParser(std::string_view s) : src_(s) {}

    std::optional<JsonValue> parseRoot() {
        skipWs();
        auto val = parseValue(0);
        if (!val) return std::nullopt;
        skipWs();
        if (pos_ != src_.size()) return std::nullopt;
        return val;
    }

private:
    static constexpr int kMaxDepth = 96;
    std::string_view src_;
    size_t pos_ = 0;

    void skipWs() {
        while (pos_ < src_.size()) {
            char c = src_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(std::string_view lit) {
        if (src_.substr(pos_, lit.size()) == lit) {
            pos_ += lit.size();
            return true;
        }
        return false;
    }

    std::optional<JsonValue> parseValue(int depth) {
        if (depth > kMaxDepth) return std::nullopt;
        skipWs();
        if (pos_ >= src_.size()) return std::nullopt;
        char c = src_[pos_];
        if (c == '{') return parseObject(depth + 1);
        if (c == '[') return parseArray(depth + 1);
        if (c == '"') {
            auto s = parseString();
            if (!s) return std::nullopt;
            return JsonValue(std::move(*s));
        }
        if (c == 't') {
            if (consume("true")) return JsonValue(true);
            return std::nullopt;
        }
        if (c == 'f') {
            if (consume("false")) return JsonValue(false);
            return std::nullopt;
        }
        if (c == 'n') {
            if (consume("null")) return JsonValue(nullptr);
            return std::nullopt;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parseNumber();
        }
        return std::nullopt;
    }

    static void appendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    std::optional<uint16_t> parseHex4() {
        if (pos_ + 4 > src_.size()) return std::nullopt;
        uint16_t val = 0;
        for (int i = 0; i < 4; ++i) {
            char c = src_[pos_++];
            val <<= 4;
            if (c >= '0' && c <= '9') val |= static_cast<uint16_t>(c - '0');
            else if (c >= 'a' && c <= 'f') val |= static_cast<uint16_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') val |= static_cast<uint16_t>(c - 'A' + 10);
            else return std::nullopt;
        }
        return val;
    }

    std::optional<std::string> parseString() {
        if (pos_ >= src_.size() || src_[pos_] != '"') return std::nullopt;
        ++pos_;
        std::string out;
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
            if (c == '\\') {
                if (pos_ >= src_.size()) return std::nullopt;
                char esc = src_[pos_++];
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
                        auto u1 = parseHex4();
                        if (!u1) return std::nullopt;
                        uint32_t cp = *u1;
                        if (cp >= 0xD800 && cp <= 0xDBFF) {
                            if (pos_ + 2 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                                pos_ += 2;
                                auto u2 = parseHex4();
                                if (!u2 || *u2 < 0xDC00 || *u2 > 0xDFFF) return std::nullopt;
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (*u2 - 0xDC00));
                            }
                        }
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return std::nullopt;
                }
            } else {
                out.push_back(c);
            }
        }
        return std::nullopt;
    }

    std::optional<JsonValue> parseNumber() {
        size_t start = pos_;
        if (pos_ < src_.size() && src_[pos_] == '-') ++pos_;
        if (pos_ >= src_.size()) return std::nullopt;
        if (src_[pos_] == '0') {
            ++pos_;
        } else if (src_[pos_] >= '1' && src_[pos_] <= '9') {
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        } else {
            return std::nullopt;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return std::nullopt;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            if (pos_ >= src_.size() || src_[pos_] < '0' || src_[pos_] > '9') return std::nullopt;
            while (pos_ < src_.size() && src_[pos_] >= '0' && src_[pos_] <= '9') ++pos_;
        }
        std::string tmp(src_.substr(start, pos_ - start));
        char* endPtr = nullptr;
        double d = std::strtod(tmp.c_str(), &endPtr);
        if (!endPtr || endPtr != tmp.c_str() + tmp.size() || !std::isfinite(d)) {
            return std::nullopt;
        }
        return JsonValue(d);
    }

    std::optional<JsonValue> parseArray(int depth) {
        ++pos_; // '['
        JsonValue::Array arr;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (pos_ < src_.size()) {
            auto elem = parseValue(depth);
            if (!elem) return std::nullopt;
            arr.push_back(std::move(*elem));
            skipWs();
            if (pos_ >= src_.size()) return std::nullopt;
            if (src_[pos_] == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            if (src_[pos_] != ',') return std::nullopt;
            ++pos_;
        }
        return std::nullopt;
    }

    std::optional<JsonValue> parseObject(int depth) {
        ++pos_; // '{'
        JsonValue::Object obj;
        skipWs();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (pos_ < src_.size()) {
            skipWs();
            auto key = parseString();
            if (!key) return std::nullopt;
            skipWs();
            if (pos_ >= src_.size() || src_[pos_] != ':') return std::nullopt;
            ++pos_;
            auto val = parseValue(depth);
            if (!val) return std::nullopt;
            obj.insert_or_assign(std::move(*key), std::move(*val));
            skipWs();
            if (pos_ >= src_.size()) return std::nullopt;
            if (src_[pos_] == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            if (src_[pos_] != ',') return std::nullopt;
            ++pos_;
        }
        return std::nullopt;
    }
};

std::string escapeJsonString(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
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
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
    return out;
}

} // namespace

std::optional<JsonValue> JsonValue::parse(std::string_view text) {
    // Strip UTF-8 BOM if present
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        text.remove_prefix(3);
    }
    JsonParser p(text);
    return p.parseRoot();
}

std::optional<JsonValue> JsonValue::extractAndParseObject(std::string_view text) {
    if (auto direct = parse(text)) {
        if (direct->isObject()) return direct;
    }
    size_t start = text.find('{');
    size_t end = text.rfind('}');
    if (start == std::string_view::npos || end == std::string_view::npos || start >= end) {
        return std::nullopt;
    }
    return parse(text.substr(start, end - start + 1));
}

std::string JsonValue::dump(bool pretty, int indent) const {
    if (isNull()) return "null";
    if (auto b = asBool()) return *b ? "true" : "false";
    if (auto d = asDouble()) {
        if (!std::isfinite(*d)) return "0";
        double intPart = 0.0;
        if (std::modf(*d, &intPart) == 0.0 && std::abs(*d) < 9007199254740992.0) {
            return std::to_string(static_cast<int64_t>(*d));
        }
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.6g", *d);
        return buf;
    }
    if (auto s = asString()) {
        return escapeJsonString(*s);
    }
    if (const auto* arr = asArray()) {
        if (arr->empty()) return "[]";
        std::string out = "[";
        for (size_t i = 0; i < arr->size(); ++i) {
            if (i > 0) out += ",";
            if (pretty) {
                out += "\n";
                out.append(static_cast<size_t>(indent + 2), ' ');
            }
            out += (*arr)[i].dump(pretty, indent + 2);
        }
        if (pretty) {
            out += "\n";
            out.append(static_cast<size_t>(indent), ' ');
        }
        out += "]";
        return out;
    }
    if (const auto* obj = asObject()) {
        if (obj->empty()) return "{}";
        std::string out = "{";
        bool first = true;
        for (const auto& [k, v] : *obj) {
            if (!first) out += ",";
            first = false;
            if (pretty) {
                out += "\n";
                out.append(static_cast<size_t>(indent + 2), ' ');
            }
            out += escapeJsonString(k);
            out += pretty ? ": " : ":";
            out += v.dump(pretty, indent + 2);
        }
        if (pretty) {
            out += "\n";
            out.append(static_cast<size_t>(indent), ' ');
        }
        out += "}";
        return out;
    }
    return "null";
}

} // namespace gg
