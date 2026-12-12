#include "controllers/MiniAppController.h"

#include <drogon/drogon.h>

#include "filters/MiniAppAuthFilter.h"
#include "repositories/UsersRepository.h"
#include "services/EntriesService.h"
#include "services/UserService.h"
#include "utils/ErrorResponse.h"
#include "utils/Json.h"
#include "utils/UserJson.h"

namespace vdaily::controllers {

namespace {

services::UserService userService() {
    return services::UserService{repositories::UsersRepository{drogon::app().getDbClient("default")}};
}

drogon::HttpResponsePtr userNotFound() {
    // The Mini App opens from the bot, so the user normally exists; without
    // /start there is nothing to show yet.
    return utils::makeError(drogon::k404NotFound, "USER_NOT_FOUND", "Send /start to the bot first.");
}

drogon::HttpResponsePtr viewResponse(const services::EntriesService::View& view) {
    using E = services::EntriesService::Error;
    if (view.error == E::UserNotFound) return userNotFound();
    if (view.error == E::BadRange) {
        return utils::makeError(drogon::k400BadRequest, "BAD_RANGE",
                                "Dates must be YYYY-MM-DD, from <= to, at most 62 days.");
    }
    return drogon::HttpResponse::newHttpJsonResponse(view.body);
}

}  // namespace

drogon::Task<drogon::HttpResponsePtr> MiniAppController::me(drogon::HttpRequestPtr req) const {
    const std::int64_t tg_id = filters::MiniAppAuthFilter::telegramId(req);
    auto service = userService();
    const auto user = co_await service.find(tg_id);
    if (!user) co_return userNotFound();
    co_return drogon::HttpResponse::newHttpJsonResponse(utils::toJson(*user));
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::setTimezone(drogon::HttpRequestPtr req) const {
    const auto body = utils::jsonObjectBody(req);
    if (!body || !(*body)["timezone"].isString()) {
        co_return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "timezone (IANA name) required.");
    }
    std::string timezone = (*body)["timezone"].asString();
    const std::int64_t tg_id = filters::MiniAppAuthFilter::telegramId(req);

    auto service = userService();
    const auto result = co_await service.setTimezone(tg_id, std::move(timezone));
    using O = services::UserService::TimezoneOutcome;
    if (result.outcome == O::InvalidTimezone) {
        co_return utils::makeError(drogon::k400BadRequest, "INVALID_TIMEZONE", "Unknown IANA timezone.");
    }
    if (result.outcome == O::UserNotFound) co_return userNotFound();
    co_return drogon::HttpResponse::newHttpJsonResponse(utils::toJson(*result.user));
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::today(drogon::HttpRequestPtr req) const {
    std::optional<std::string> date;
    if (const std::string& d = req->getParameter("date"); !d.empty()) date = d;
    const std::int64_t tg_id = filters::MiniAppAuthFilter::telegramId(req);
    services::EntriesService service{drogon::app().getDbClient("default")};
    const auto view = co_await service.today(tg_id, std::move(date));
    co_return viewResponse(view);
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::calendar(drogon::HttpRequestPtr req) const {
    std::string from = req->getParameter("from");
    std::string to = req->getParameter("to");
    const std::int64_t tg_id = filters::MiniAppAuthFilter::telegramId(req);
    services::EntriesService service{drogon::app().getDbClient("default")};
    const auto view = co_await service.calendar(tg_id, std::move(from), std::move(to));
    co_return viewResponse(view);
}

drogon::Task<drogon::HttpResponsePtr> MiniAppController::expenses(drogon::HttpRequestPtr req) const {
    std::string from = req->getParameter("from");
    std::string to = req->getParameter("to");
    const std::int64_t tg_id = filters::MiniAppAuthFilter::telegramId(req);
    services::EntriesService service{drogon::app().getDbClient("default")};
    const auto view = co_await service.expenses(tg_id, std::move(from), std::move(to));
    co_return viewResponse(view);
}

}  // namespace vdaily::controllers
