#pragma once

#include <drogon/HttpResponse.h>
#include <json/json.h>

#include <string>
#include <string_view>

namespace vdaily::utils {

// Error body shared by every endpoint: { "code": "...", "message": "..." }.
// `code` is a stable machine-readable token; `message` is for developers.
inline drogon::HttpResponsePtr makeError(drogon::HttpStatusCode status,
                                         std::string_view code,
                                         std::string_view message) {
    Json::Value body;
    body["code"] = std::string(code);
    body["message"] = std::string(message);
    auto resp = drogon::HttpResponse::newHttpJsonResponse(std::move(body));
    resp->setStatusCode(status);
    return resp;
}

}  // namespace vdaily::utils
