#include "controllers/InternalUsersController.h"

#include <drogon/drogon.h>

#include "repositories/UsersRepository.h"
#include "services/UserService.h"
#include "utils/ErrorResponse.h"
#include "utils/Json.h"
#include "utils/UserJson.h"

namespace vdaily::controllers {

namespace {

services::UserService userService() {
    return services::UserService{repositories::UsersRepository{drogon::app().getDbClient("default")}};
}

}  // namespace

drogon::Task<drogon::HttpResponsePtr> InternalUsersController::start(drogon::HttpRequestPtr req) const {
    const auto body = utils::jsonObjectBody(req);
    if (!body) co_return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "JSON object body required.");
    const auto tg_id = utils::positiveInt64(*body, "tg_id");
    if (!tg_id) co_return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "tg_id must be a positive integer.");

    bool ok = true;
    domain::TelegramProfile profile;
    profile.tg_id = *tg_id;
    profile.username = utils::optionalString(*body, "username", ok);
    profile.first_name = utils::optionalString(*body, "first_name", ok);
    profile.language_code = utils::optionalString(*body, "language_code", ok);
    if (!ok) co_return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "Profile fields must be strings.");

    auto service = userService();
    const auto result = co_await service.start(std::move(profile));
    auto resp = drogon::HttpResponse::newHttpJsonResponse(utils::toJson(result.user));
    resp->setStatusCode(result.created ? drogon::k201Created : drogon::k200OK);
    co_return resp;
}

drogon::Task<drogon::HttpResponsePtr> InternalUsersController::setTimezone(drogon::HttpRequestPtr req,
                                                                           std::int64_t tg_id) const {
    const auto body = utils::jsonObjectBody(req);
    if (!body || !(*body)["timezone"].isString()) {
        co_return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "timezone (IANA name) required.");
    }
    std::string timezone = (*body)["timezone"].asString();

    auto service = userService();
    const auto result = co_await service.setTimezone(tg_id, std::move(timezone));
    using O = services::UserService::TimezoneOutcome;
    if (result.outcome == O::InvalidTimezone) {
        co_return utils::makeError(drogon::k400BadRequest, "INVALID_TIMEZONE", "Unknown IANA timezone.");
    }
    if (result.outcome == O::UserNotFound) {
        co_return utils::makeError(drogon::k404NotFound, "USER_NOT_FOUND", "User has not started the bot.");
    }
    co_return drogon::HttpResponse::newHttpJsonResponse(utils::toJson(*result.user));
}

}  // namespace vdaily::controllers
