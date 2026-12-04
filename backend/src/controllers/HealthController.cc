#include "controllers/HealthController.h"

#include <drogon/drogon.h>
#include <json/json.h>

#include "repositories/HealthRepository.h"

namespace vdaily::controllers {

drogon::Task<drogon::HttpResponsePtr> HealthController::get(drogon::HttpRequestPtr) const {
    Json::Value body;
    body["status"] = "ok";
    body["database"] = "ok";

    try {
        repositories::HealthRepository repo{drogon::app().getDbClient("default")};
        co_await repo.pingCoro();
    } catch (const std::exception& e) {
        // The libpq message may carry host names; keep it in the log only.
        LOG_ERROR << "health check: database ping failed: " << e.what();
        body["status"] = "degraded";
        body["database"] = "down";
    }

    const bool ok = body["status"].asString() == "ok";
    auto resp = drogon::HttpResponse::newHttpJsonResponse(std::move(body));
    resp->setStatusCode(ok ? drogon::k200OK : drogon::k503ServiceUnavailable);
    co_return resp;
}

}  // namespace vdaily::controllers
