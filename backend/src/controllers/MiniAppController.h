#pragma once

#include <drogon/HttpController.h>
#include <drogon/utils/coroutine.h>

namespace vdaily::controllers {

// Read API of the Telegram Mini App (FR-20..FR-23). Every route is behind
// MiniAppAuthFilter; the user is taken from verified initData only (NFR-08).
class MiniAppController : public drogon::HttpController<MiniAppController> {
   public:
    METHOD_LIST_BEGIN
    ADD_METHOD_TO(MiniAppController::me, "/v1/app/me", drogon::Get,
                  "vdaily::filters::MiniAppAuthFilter");
    ADD_METHOD_TO(MiniAppController::setTimezone, "/v1/app/me/timezone", drogon::Put,
                  "vdaily::filters::MiniAppAuthFilter");
    // FR-21: events, tasks, expenses and meals of one local date.
    ADD_METHOD_TO(MiniAppController::today, "/v1/app/today", drogon::Get,
                  "vdaily::filters::MiniAppAuthFilter");
    // FR-22: calendar events in a date range.
    ADD_METHOD_TO(MiniAppController::calendar, "/v1/app/calendar", drogon::Get,
                  "vdaily::filters::MiniAppAuthFilter");
    // FR-23: expenses in a date range with per-category totals.
    ADD_METHOD_TO(MiniAppController::expenses, "/v1/app/expenses", drogon::Get,
                  "vdaily::filters::MiniAppAuthFilter");
    METHOD_LIST_END

    drogon::Task<drogon::HttpResponsePtr> me(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> setTimezone(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> today(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> calendar(drogon::HttpRequestPtr req) const;
    drogon::Task<drogon::HttpResponsePtr> expenses(drogon::HttpRequestPtr req) const;
};

}  // namespace vdaily::controllers
