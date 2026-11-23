#pragma once

#include <drogon/HttpController.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>

namespace vdaily::controllers {

// Bot-facing user lifecycle. Called only by the tgbot (InternalAuthFilter).
class InternalUsersController : public drogon::HttpController<InternalUsersController> {
   public:
    METHOD_LIST_BEGIN
    // FR-01, FR-24: /start upserts the user and records the first contact.
    ADD_METHOD_TO(InternalUsersController::start, "/v1/internal/users/start", drogon::Post,
                  "vdaily::filters::InternalAuthFilter");
    // FR-25: the bot asks for the timezone and stores it here.
    ADD_METHOD_TO(InternalUsersController::setTimezone, "/v1/internal/users/{tg_id}/timezone",
                  drogon::Put, "vdaily::filters::InternalAuthFilter");
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> start(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> setTimezone(drogon::HttpRequestPtr req, std::int64_t tg_id) const;
};

}  // namespace vdaily::controllers
