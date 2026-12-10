#include "utils/Json.h"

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

std::optional<std::string> optionalString(const Json::Value& obj, const char* key, bool& ok) {
    if (!obj.isMember(key) || obj[key].isNull()) return std::nullopt;
    if (!obj[key].isString()) {
        ok = false;
        return std::nullopt;
    }
    return obj[key].asString();
}

Json::Value orNull(const std::optional<std::string>& value) {
    return value ? Json::Value(*value) : Json::Value(Json::nullValue);
}

}  // namespace vdaily::utils
