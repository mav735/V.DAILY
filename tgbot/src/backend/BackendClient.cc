#include "backend/BackendClient.h"

#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>
#include <drogon/UploadFile.h>

#include <vector>

namespace vdaily::tgbot::backend {

namespace {

// Speech recognition and extraction may take a while (NFR-01: 10 s, NFR-02: 20 s).
constexpr double kDraftTimeoutSec = 60.0;
constexpr double kDefaultTimeoutSec = 10.0;

void putOptional(Json::Value& obj, const char* key, const std::optional<std::string>& value) {
    if (value) obj[key] = *value;
}

}  // namespace

BackendClient::BackendClient(const std::string& base_url, std::string internal_secret)
    : client_(drogon::HttpClient::newHttpClient(base_url)), secret_(std::move(internal_secret)) {}

Reply BackendClient::send(const drogon::HttpRequestPtr& req, double timeout_sec) {
    req->addHeader("X-Internal-Token", secret_);
    const auto [result, resp] = client_->sendRequest(req, timeout_sec);
    if (result != drogon::ReqResult::Ok || !resp) {
        throw BackendUnavailable(std::string(req->path()) + ": " + drogon::to_string(result));
    }
    Reply reply;
    reply.status = static_cast<int>(resp->getStatusCode());
    if (const auto json = resp->getJsonObject()) reply.body = *json;
    if (!reply.ok()) reply.code = reply.body["code"].asString();
    return reply;
}

Reply BackendClient::startUser(const Profile& profile) {
    Json::Value body;
    body["tg_id"] = Json::Int64(profile.tg_id);
    putOptional(body, "username", profile.username);
    putOptional(body, "first_name", profile.first_name);
    putOptional(body, "language_code", profile.language_code);
    auto req = drogon::HttpRequest::newHttpJsonRequest(body);
    req->setMethod(drogon::Post);
    req->setPath("/v1/internal/users/start");
    return send(req, kDefaultTimeoutSec);
}

Reply BackendClient::setTimezone(std::int64_t tg_id, const std::string& timezone) {
    Json::Value body;
    body["timezone"] = timezone;
    auto req = drogon::HttpRequest::newHttpJsonRequest(body);
    req->setMethod(drogon::Put);
    req->setPath("/v1/internal/users/" + std::to_string(tg_id) + "/timezone");
    return send(req, kDefaultTimeoutSec);
}

Reply BackendClient::createTextDraft(std::int64_t tg_id, const std::string& text) {
    Json::Value body;
    body["tg_id"] = Json::Int64(tg_id);
    body["text"] = text;
    auto req = drogon::HttpRequest::newHttpJsonRequest(body);
    req->setMethod(drogon::Post);
    req->setPath("/v1/internal/drafts");
    return send(req, kDraftTimeoutSec);
}

Reply BackendClient::createVoiceDraft(std::int64_t tg_id, int duration_sec, const std::string& ogg) {
    // The file lives in `ogg` for the whole call: UploadFile only points at it.
    const std::vector<drogon::UploadFile> files{
        drogon::UploadFile(ogg.data(), ogg.size(), "voice.ogg", "file", drogon::CT_NONE)};
    auto req = drogon::HttpRequest::newFileUploadRequest(files);
    req->setMethod(drogon::Post);
    req->setPath("/v1/internal/drafts/voice");
    req->setParameter("tg_id", std::to_string(tg_id));
    req->setParameter("duration_sec", std::to_string(duration_sec));
    return send(req, kDraftTimeoutSec);
}

Reply BackendClient::draftAction(std::int64_t tg_id, const std::string& draft_id, const char* action) {
    Json::Value body;
    body["tg_id"] = Json::Int64(tg_id);
    auto req = drogon::HttpRequest::newHttpJsonRequest(body);
    req->setMethod(drogon::Post);
    req->setPath("/v1/internal/drafts/" + draft_id + "/" + action);
    return send(req, kDefaultTimeoutSec);
}

Reply BackendClient::getDraft(std::int64_t tg_id, const std::string& draft_id) {
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPath("/v1/internal/drafts/" + draft_id);
    req->setParameter("tg_id", std::to_string(tg_id));
    return send(req, kDefaultTimeoutSec);
}

Reply BackendClient::confirmDraft(std::int64_t tg_id, const std::string& draft_id) {
    return draftAction(tg_id, draft_id, "confirm");
}

Reply BackendClient::correctDraft(std::int64_t tg_id, const std::string& draft_id) {
    return draftAction(tg_id, draft_id, "correct");
}

Reply BackendClient::cancelDraft(std::int64_t tg_id, const std::string& draft_id) {
    return draftAction(tg_id, draft_id, "cancel");
}

Reply BackendClient::dueReminders(int limit) {
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPath("/v1/internal/reminders/due");
    req->setParameter("limit", std::to_string(limit));
    return send(req, kDefaultTimeoutSec);
}

Reply BackendClient::reminderSent(const std::string& reminder_id) {
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Post);
    req->setPath("/v1/internal/reminders/" + reminder_id + "/sent");
    return send(req, kDefaultTimeoutSec);
}

}  // namespace vdaily::tgbot::backend
