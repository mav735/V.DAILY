#pragma once

#include <drogon/HttpController.h>
#include <drogon/utils/coroutine.h>

#include <string>

namespace vdaily::controllers {

// FR-14: reminders are a queue in Postgres drained by the tgbot, because only
// the bot talks to Telegram. The bot polls `due` (?limit=1..100, default 50),
// sends each, then acknowledges it with `sent` (404 for an unknown id).
class InternalRemindersController : public drogon::HttpController<InternalRemindersController> {
   public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(InternalRemindersController::due, "/v1/internal/reminders/due", drogon::Get,
                  "vdaily::filters::InternalAuthFilter");
    ADD_METHOD_TO(InternalRemindersController::markSent, "/v1/internal/reminders/{id}/sent",
                  drogon::Post, "vdaily::filters::InternalAuthFilter");
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> due(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> markSent(drogon::HttpRequestPtr req, std::string id) const;
};

}  // namespace vdaily::controllers
