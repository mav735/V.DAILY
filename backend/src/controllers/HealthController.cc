#include "controllers/HealthController.h"

#include <json/json.h>

namespace vdaily::controllers {

drogon::Task<drogon::HttpResponsePtr> HealthController::get(drogon::HttpRequestPtr) const {
    Json::Value body;
    body["status"] = "ok";
    co_return drogon::HttpResponse::newHttpJsonResponse(std::move(body));
}

}  // namespace vdaily::controllers
