#include "controllers/InternalDraftsController.h"

#include <drogon/drogon.h>

#include <cstdint>
#include <optional>

#include <drogon/MultiPart.h>

#include "domain/MessageLimit.h"
#include "repositories/UsersRepository.h"
#include "services/DraftService.h"
#include "services/UserService.h"
#include "utils/DraftJson.h"
#include "utils/ErrorResponse.h"
#include "utils/Json.h"
#include "utils/Limits.h"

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

// Checks shared by text and voice before any expensive work: the per-user
// rate limit, then that the bot registered the user. Null when all is well.
drogon::Task<drogon::HttpResponsePtr> admitDraft(std::int64_t tg_id) {
    if (!utils::draftsLimiter().allow(tg_id)) {
        co_return utils::makeError(drogon::k429TooManyRequests, "RATE_LIMITED", "Too many messages, wait a minute.");
    }
    services::UserService users{repositories::UsersRepository{drogon::app().getDbClient("default")}};
    const auto user = co_await users.find(tg_id);
    if (!user) co_return utils::makeError(drogon::k404NotFound, "USER_NOT_FOUND", "User has not started the bot.");
    co_return nullptr;
}

drogon::HttpResponsePtr messageLimitError(domain::MessageCheck check, bool transcript) {
    using C = domain::MessageCheck;
    switch (check) {
        case C::Empty:
            return utils::makeError(drogon::k422UnprocessableEntity, "EMPTY_MESSAGE", "The message is empty.");
        case C::TooLong:
            return transcript ? utils::makeError(drogon::k422UnprocessableEntity, "TRANSCRIPT_TOO_LONG",
                                                 "The transcript is longer than 1000 characters.")
                              : utils::makeError(drogon::k422UnprocessableEntity, "MESSAGE_TOO_LONG",
                                                 "The message is longer than 1000 characters.");
        case C::InvalidUtf8:
            return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "text must be UTF-8.");
        case C::Ok: break;
    }
    return nullptr;
}

}  // namespace

// FR-02, FR-27: the limit is checked before a draft exists, so an
// over-limit message leaves nothing behind.
drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::createFromText(drogon::HttpRequestPtr req) const {
    std::optional<Json::Value> body;
    const auto tg_id = bodyTgId(req, body);
    if (!tg_id) co_return badRequest("JSON body with tg_id required.");
    if (!(*body)["text"].isString()) co_return badRequest("text must be a string.");
    const std::string text = (*body)["text"].asString();

    auto rejected = co_await admitDraft(*tg_id);
    if (rejected) co_return rejected;
    if (auto error = messageLimitError(domain::checkMessage(text), /*transcript=*/false)) co_return error;

    // Extraction and classification arrive with I05/I06.
    co_return utils::notImplemented();
}

// FR-03: multipart tg_id, duration_sec, file (OGG/Opus from Telegram).
drogon::Task<drogon::HttpResponsePtr> InternalDraftsController::createFromVoice(drogon::HttpRequestPtr req) const {
    drogon::MultiPartParser form;
    if (form.parse(req) != 0) co_return badRequest("multipart/form-data body required.");
    const auto tg_id = utils::positiveInt64(form.getParameter<std::string>("tg_id"));
    if (!tg_id) co_return badRequest("tg_id required.");
    const std::string duration = form.getParameter<std::string>("duration_sec");
    if (!duration.empty() && !utils::positiveInt64(duration) && duration != "0") {
        co_return badRequest("duration_sec must be a non-negative integer.");
    }
    const auto& files = form.getFiles();
    if (files.size() != 1 || files[0].fileLength() == 0) co_return badRequest("Exactly one non-empty file required.");

    auto rejected = co_await admitDraft(*tg_id);
    if (rejected) co_return rejected;

    // Speech recognition arrives with I04; its transcript then goes through
    // checkMessage() (TRANSCRIPT_TOO_LONG) before extraction.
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
