#pragma once
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tank {

struct JsonValue {
    using Array = std::vector<JsonValue>;
    using Object = std::vector<std::pair<std::string, JsonValue>>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Array, Object>;

    Storage data{nullptr};

    JsonValue() = default;
    JsonValue(std::nullptr_t) : data(nullptr) {}
    JsonValue(bool v) : data(v) {}
    JsonValue(int v) : data(double(v)) {}
    JsonValue(int64_t v) : data(double(v)) {}
    JsonValue(uint32_t v) : data(double(v)) {}
    JsonValue(double v) : data(v) {}
    JsonValue(const char *v) : data(std::string(v ? v : "")) {}
    JsonValue(std::string_view v) : data(std::string(v)) {}
    JsonValue(std::string v) : data(std::move(v)) {}
    JsonValue(Array v) : data(std::move(v)) {}
    JsonValue(Object v) : data(std::move(v)) {}

    static JsonValue object(std::initializer_list<std::pair<std::string, JsonValue>> items = {}) {
        Object obj;
        obj.reserve(items.size());
        for (const auto &kv : items)
            obj.emplace_back(kv.first, kv.second);
        return JsonValue(std::move(obj));
    }

    static JsonValue array(std::initializer_list<JsonValue> items = {}) {
        return JsonValue(Array(items.begin(), items.end()));
    }

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isNumber() const { return std::holds_alternative<double>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isArray() const { return std::holds_alternative<Array>(data); }
    bool isObject() const { return std::holds_alternative<Object>(data); }

    bool asBool(bool fallback = false) const { return isBool() ? std::get<bool>(data) : fallback; }
    double asNumber(double fallback = 0.0) const { return isNumber() ? std::get<double>(data) : fallback; }
    const std::string &asString() const {
        static const std::string empty;
        return isString() ? std::get<std::string>(data) : empty;
    }
    const Array &asArray() const {
        static const Array empty;
        return isArray() ? std::get<Array>(data) : empty;
    }
    Array &asArray() { return std::get<Array>(data); }
    const Object &asObject() const {
        static const Object empty;
        return isObject() ? std::get<Object>(data) : empty;
    }
    Object &asObject() { return std::get<Object>(data); }

    const JsonValue *find(std::string_view key) const {
        if (!isObject())
            return nullptr;
        for (const auto &kv : std::get<Object>(data))
            if (kv.first == key)
                return &kv.second;
        return nullptr;
    }

    void set(std::string key, JsonValue value) {
        if (!isObject())
            data = Object{};
        auto &obj = std::get<Object>(data);
        for (auto &kv : obj)
            if (kv.first == key) {
                kv.second = std::move(value);
                return;
            }
        obj.emplace_back(std::move(key), std::move(value));
    }
};

bool parseJson(std::string_view input, JsonValue &out, std::string &error, int maxDepth = 16);
std::string serializeJson(const JsonValue &value);

} // namespace tank
