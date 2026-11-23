#pragma once

#include <drogon/HttpController.h>
#include <drogon/utils/coroutine.h>

namespace vdaily::controllers {

// Liveness probe for docker HEALTHCHECK and monitoring (NFR-04): 200 when the
// database answers, 503 "degraded" when it does not.
class HealthController : public drogon::HttpController<HealthController> {
   public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(HealthController::get, "/health", drogon::Get);
    ADD_METHOD_TO(HealthController::get, "/v1/health", drogon::Get);
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> get(drogon::HttpRequestPtr req) const;
};

}  // namespace vdaily::controllers
