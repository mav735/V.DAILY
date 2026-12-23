#pragma once

#include <drogon/HttpClient.h>

#include <string>

#include "backend/BackendApi.h"

namespace vdaily::tgbot::backend {

// BackendApi over HTTP with X-Internal-Token. Blocking: call it only from the
// bot's own threads.
class BackendClient : public BackendApi {
   public:
    BackendClient(const std::string& base_url, std::string internal_secret);

    Reply startUser(const Profile& profile) override;
    Reply setTimezone(std::int64_t tg_id, const std::string& timezone) override;
    Reply createTextDraft(std::int64_t tg_id, const std::string& text) override;
    Reply createVoiceDraft(std::int64_t tg_id, int duration_sec, const std::string& ogg) override;
    Reply getDraft(std::int64_t tg_id, const std::string& draft_id) override;
    Reply confirmDraft(std::int64_t tg_id, const std::string& draft_id) override;
    Reply correctDraft(std::int64_t tg_id, const std::string& draft_id) override;
    Reply cancelDraft(std::int64_t tg_id, const std::string& draft_id) override;
    Reply dueReminders(int limit) override;
    Reply reminderSent(const std::string& reminder_id) override;

   private:
    Reply send(const drogon::HttpRequestPtr& req, double timeout_sec);
    // POST /v1/internal/drafts/{id}/{action} with {"tg_id"}.
    Reply draftAction(std::int64_t tg_id, const std::string& draft_id, const char* action);

    drogon::HttpClientPtr client_;
    std::string secret_;
};

}  // namespace vdaily::tgbot::backend
