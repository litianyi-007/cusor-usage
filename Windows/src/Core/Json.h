#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace gg {

struct JsonValue {
    using Object = std::map<std::string, JsonValue, std::less<>>;
    using Array = std::vector<JsonValue>;

    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data = nullptr;

    JsonValue() = default;
    JsonValue(std::nullptr_t) : data(nullptr) {}
    JsonValue(bool b) : data(b) {}
    JsonValue(double d) : data(d) {}
    JsonValue(int i) : data(static_cast<double>(i)) {}
    JsonValue(int64_t i) : data(static_cast<double>(i)) {}
    JsonValue(std::string s) : data(std::move(s)) {}
    JsonValue(const char* s) : data(std::string(s ? s : "")) {}
    JsonValue(Array a) : data(std::move(a)) {}
    JsonValue(Object o) : data(std::move(o)) {}

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const { return std::holds_alternative<Array>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }

    std::optional<bool> asBool() const {
        if (auto* p = std::get_if<bool>(&data)) return *p;
        return std::nullopt;
    }

    std::optional<double> asDouble() const {
        if (auto* p = std::get_if<double>(&data)) return *p;
        return std::nullopt;
    }

    std::optional<int64_t> asInt64() const {
        if (auto* p = std::get_if<double>(&data)) return static_cast<int64_t>(*p);
        return std::nullopt;
    }

    std::optional<std::string> asString() const {
        if (auto* p = std::get_if<std::string>(&data)) return *p;
        return std::nullopt;
    }

    const Array* asArray() const { return std::get_if<Array>(&data); }
    const Object* asObject() const { return std::get_if<Object>(&data); }
    Object* asObjectMut() { return std::get_if<Object>(&data); }

    const JsonValue* get(std::string_view key) const {
        const auto* obj = asObject();
        if (!obj) return nullptr;
        auto it = obj->find(key);
        return it == obj->end() ? nullptr : &it->second;
    }

    std::optional<std::string> getString(std::string_view key) const {
        const auto* v = get(key);
        return v ? v->asString() : std::nullopt;
    }

    std::optional<double> getDouble(std::string_view key) const {
        const auto* v = get(key);
        return v ? v->asDouble() : std::nullopt;
    }

    std::optional<int> getInt(std::string_view key) const {
        const auto* v = get(key);
        if (!v) return std::nullopt;
        if (auto d = v->asDouble()) return static_cast<int>(*d);
        return std::nullopt;
    }

    std::optional<bool> getBool(std::string_view key) const {
        const auto* v = get(key);
        return v ? v->asBool() : std::nullopt;
    }

    std::string dump(bool pretty = true, int indent = 0) const;
    static std::optional<JsonValue> parse(std::string_view text);
    static std::optional<JsonValue> extractAndParseObject(std::string_view text);
};

} // namespace gg
