#include "controllers/InternalDraftsController.h"

#include <drogon/drogon.h>

#include <cstdint>
#include <optional>

#include "services/DraftService.h"
#include "utils/DraftJson.h"
#include "utils/ErrorResponse.h"
#include "utils/Json.h"

namespace vdaily::controllers {

namespace {

using Error = services::DraftService::Error;

services::DraftService draftService() { return services::DraftService{drogon::app().getDbClient("default")}; }

std::string joined(const std::vector<std::string>& parts) {
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : "; ") + p;
    return out;
}

drogon::HttpResponsePtr errorResponse(Error error, const std::vector<std::string>& details) {
    switch (error) {
        case Error::NotFound:
            return utils::makeError(drogon::k404NotFound, "DRAFT_NOT_FOUND", "No such draft for this user.");
        case Error::ItemNotFound:
            return utils::makeError(drogon::k404NotFound, "ITEM_NOT_FOUND", "No such item in the draft.");
        case Error::NotEditable:
            return utils::makeError(drogon::k409Conflict, "DRAFT_NOT_EDITABLE", "The draft is not awaiting review.");
        case Error::Expired:
            return utils::makeError(drogon::k409Conflict, "DRAFT_EXPIRED", "The draft has expired.");
        case Error::Incomplete:
            return utils::makeError(drogon::k409Conflict, "DRAFT_INCOMPLETE", "Missing required fields: " + joined(details));
        case Error::TimezoneRequired:
            return utils::makeError(drogon::k409Conflict, "TIMEZONE_REQUIRED", "Set the user's timezone first.");
        case Error::InvalidFields:
            return utils::makeError(drogon::k422UnprocessableEntity, "INVALID_FIELDS", joined(details));
        case Error::None: break;
    }
    return utils::makeError(drogon::k500InternalServerError, "INTERNAL_ERROR", "An internal error occurred.");
}

drogon::HttpResponsePtr badRequest(const char* message) {
    return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", message);
}

// The owner sent by the bot: a JSON body {"tg_id": ...}.
std::optional<std::int64_t> bodyTgId(const drogon::HttpRequestPtr& req, std::optional<Json::Value>& body) {
    body = utils::jsonObjectBody(req);
    if (!body) return std::nullopt;
    return utils::positiveInt64(*body, "tg_id");
}

}  // namespace

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::createFromText(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::createFromVoice(drogon::HttpRequestPtr) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::get(drogon::HttpRequestPtr req, std::string id) const {
    const auto tg_id = utils::positiveInt64(req->getParameter("tg_id"));
    if (!tg_id) co_return badRequest("Query parameter tg_id required.");
    if (!utils::isUuid(id)) co_return errorResponse(Error::NotFound, {});

    auto service = draftService();
    const auto result = co_await service.get(std::move(id), *tg_id);
    if (result.error != Error::None) co_return errorResponse(result.error, result.details);
    co_return drogon::HttpResponse::newHttpJsonResponse(utils::toJson(*result.draft));
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::patchItem(drogon::HttpRequestPtr req, std::string id,
                                                                          std::string item_id) const {
    std::optional<Json::Value> body;
    const auto tg_id = bodyTgId(req, body);
    if (!tg_id) co_return badRequest("JSON body with tg_id required.");

    std::optional<domain::Category> category;
    if (body->isMember("category")) {
        category = (*body)["category"].isString() ? domain::parseCategory((*body)["category"].asString())
                                                  : std::nullopt;
        if (!category) co_return badRequest("category must be calendar, finance, food, task or journal.");
    }
    std::optional<Json::Value> fields;
    if (body->isMember("fields")) {
        if (!(*body)["fields"].isObject()) co_return badRequest("fields must be an object.");
        fields = (*body)["fields"];
    }
    if (!category && !fields) co_return badRequest("Nothing to change: send category and/or fields.");
    if (!utils::isUuid(id)) co_return errorResponse(Error::NotFound, {});
    if (!utils::isUuid(item_id)) co_return errorResponse(Error::ItemNotFound, {});

    auto service = draftService();
    const auto result = co_await service.patchItem(std::move(id), std::move(item_id), *tg_id, category, std::move(fields));
    if (result.error != Error::None) co_return errorResponse(result.error, result.details);
    co_return drogon::HttpResponse::newHttpJsonResponse(utils::toJson(*result.draft));
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::clarify(drogon::HttpRequestPtr, std::string) const {
    co_return utils::notImplemented();
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::confirm(drogon::HttpRequestPtr req, std::string id) const {
    std::optional<Json::Value> body;
    const auto tg_id = bodyTgId(req, body);
    if (!tg_id) co_return badRequest("JSON body with tg_id required.");
    if (!utils::isUuid(id)) co_return errorResponse(Error::NotFound, {});

    auto service = draftService();
    const std::string draft_id = id;
    const auto result = co_await service.confirm(std::move(id), *tg_id);
    if (result.error != Error::None) co_return errorResponse(result.error, result.details);

    Json::Value out;
    out["draft_id"] = draft_id;
    out["status"] = "saved";
    out["entry_ids"] = Json::Value(Json::arrayValue);
    for (const auto& e : result.entry_ids) out["entry_ids"].append(e);
    co_return drogon::HttpResponse::newHttpJsonResponse(std::move(out));
}

drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::cancel(drogon::HttpRequestPtr req, std::string id) const {
    std::optional<Json::Value> body;
    const auto tg_id = bodyTgId(req, body);
    if (!tg_id) co_return badRequest("JSON body with tg_id required.");
    if (!utils::isUuid(id)) co_return errorResponse(Error::NotFound, {});

    auto service = draftService();
    const auto result = co_await service.cancel(std::move(id), *tg_id);
    if (result.error != Error::None) co_return errorResponse(result.error, result.details);
    co_return drogon::HttpResponse::newHttpJsonResponse(utils::toJson(*result.draft));
}

}  // namespace vdaily::controllers
