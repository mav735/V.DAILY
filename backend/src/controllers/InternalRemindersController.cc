#include "controllers/InternalRemindersController.h"

#include <drogon/drogon.h>

#include "services/ReminderService.h"
#include "utils/ErrorResponse.h"
#include "utils/Json.h"

namespace vdaily::controllers {

namespace {

constexpr int kDefaultLimit = 50;
constexpr int kMaxLimit = 100;

services::ReminderService reminderService() {
    return services::ReminderService{drogon::app().getDbClient("default")};
}

Json::Value toJson(const domain::DueReminder& r) {
    Json::Value v;
    v["id"] = r.id;
    v["tg_id"] = Json::Int64(r.tg_id);
    v["remind_at"] = r.remind_at;
    v["title"] = r.title;
    v["event_date"] = r.event_date;
    v["event_time"] = r.event_time;
    v["days_until"] = r.days_until;
    return v;
}

}  // namespace

drogon::Task<drogon::HttpResponsePtr> InternalRemindersController::due(drogon::HttpRequestPtr req) const {
    int limit = kDefaultLimit;
    if (const std::string raw = req->getParameter("limit"); !raw.empty()) {
        const auto parsed = utils::positiveInt64(raw);
        if (!parsed || *parsed > kMaxLimit) {
            co_return utils::makeError(drogon::k400BadRequest, "BAD_REQUEST", "limit must be from 1 to 100.");
        }
        limit = static_cast<int>(*parsed);
    }
    auto service = reminderService();
    const auto reminders = co_await service.takeDue(limit);
    Json::Value body;
    body["items"] = Json::Value(Json::arrayValue);
    for (const auto& r : reminders) body["items"].append(toJson(r));
    co_return drogon::HttpResponse::newHttpJsonResponse(std::move(body));
}

drogon::Task<drogon::HttpResponsePtr> InternalRemindersController::markSent(drogon::HttpRequestPtr,
                                                                            std::string id) const {
    bool known = false;
    if (utils::isUuid(id)) {
        auto service = reminderService();
        known = co_await service.acknowledge(std::move(id));
    }
    if (!known) co_return utils::makeError(drogon::k404NotFound, "REMINDER_NOT_FOUND", "No such reminder.");
    auto resp = drogon::HttpResponse::newHttpResponse();
    resp->setStatusCode(drogon::k204NoContent);
    co_return resp;
}

}  // namespace vdaily::controllers
