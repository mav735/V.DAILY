#include "utils/Json.h"

#include <cctype>

namespace vdaily::utils {

std::optional<Json::Value> jsonObjectBody(const drogon::HttpRequestPtr& req) {
    const auto json = req->getJsonObject();
    if (!json || !json->isObject()) return std::nullopt;
    return *json;
}

std::optional<std::int64_t> positiveInt64(const Json::Value& obj, const char* key) {
    const Json::Value& v = obj[key];
    if (!v.isInt64() || v.asInt64() <= 0) return std::nullopt;
    return v.asInt64();
}

std::optional<std::int64_t> positiveInt64(const std::string& text) {
    if (text.empty() || text.size() > 18) return std::nullopt;
    for (char c : text) {
        if (c < '0' || c > '9') return std::nullopt;
    }
    const std::int64_t value = std::stoll(text);
    if (value <= 0) return std::nullopt;
    return value;
}

std::optional<std::string> optionalString(const Json::Value& obj, const char* key, bool& ok) {
    if (!obj.isMember(key) || obj[key].isNull()) return std::nullopt;
    if (!obj[key].isString()) {
        ok = false;
        return std::nullopt;
    }
    return obj[key].asString();
}

bool isUuid(const std::string& s) {
    if (s.size() != 36) return false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? s[i] != '-' : !std::isxdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

Json::Value orNull(const std::optional<std::string>& value) {
    return value ? Json::Value(*value) : Json::Value(Json::nullValue);
}

}  // namespace vdaily::utils
