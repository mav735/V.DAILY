#pragma once

#include <drogon/HttpRequest.h>
#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace vdaily::utils {

// The request body as a JSON object, or nullopt when it is missing, not JSON
// or not an object.
std::optional<Json::Value> jsonObjectBody(const drogon::HttpRequestPtr& req);

// A positive Telegram id from `obj[key]`, or nullopt.
std::optional<std::int64_t> positiveInt64(const Json::Value& obj, const char* key);

// A positive decimal integer written as text (a query parameter), or nullopt.
std::optional<std::int64_t> positiveInt64(const std::string& text);

// `obj[key]` as a string when it is a string, nullopt when absent or null.
// Sets `ok` to false when the member exists with another type.
std::optional<std::string> optionalString(const Json::Value& obj, const char* key, bool& ok);

// Canonical textual UUID ("8-4-4-4-12" hex). Path ids are checked before
// they reach SQL, where a malformed one would be a cast error.
bool isUuid(const std::string& s);

// Null for an empty optional, the string otherwise.
Json::Value orNull(const std::optional<std::string>& value);

}  // namespace vdaily::utils
