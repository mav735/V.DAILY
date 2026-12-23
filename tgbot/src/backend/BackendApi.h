#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>

namespace vdaily::tgbot::backend {

// Profile sent on /start (FR-01).
struct Profile {
    std::int64_t tg_id{0};
    std::optional<std::string> username;
    std::optional<std::string> first_name;
    std::optional<std::string> language_code;
};

// Any HTTP answer of the backend: status, error code ("" on success), body.
struct Reply {
    int status{0};
    std::string code;
    Json::Value body;

    bool ok() const { return status >= 200 && status < 300; }
};

// The backend could not be reached or answered garbage.
class BackendUnavailable : public std::runtime_error {
   public:
    using std::runtime_error::runtime_error;
};

// /v1/internal/* calls of docs/api/openapi.yaml. Blocking; transport failures
// throw BackendUnavailable, HTTP errors come back as a Reply.
class BackendApi {
   public:
    virtual ~BackendApi() = default;

    virtual Reply startUser(const Profile& profile) = 0;
    virtual Reply setTimezone(std::int64_t tg_id, const std::string& timezone) = 0;
    virtual Reply createTextDraft(std::int64_t tg_id, const std::string& text) = 0;
    virtual Reply createVoiceDraft(std::int64_t tg_id, int duration_sec, const std::string& ogg) = 0;
    // The review buttons of a draft card (FR-07..FR-09).
    virtual Reply getDraft(std::int64_t tg_id, const std::string& draft_id) = 0;
    virtual Reply confirmDraft(std::int64_t tg_id, const std::string& draft_id) = 0;
    virtual Reply correctDraft(std::int64_t tg_id, const std::string& draft_id) = 0;
    virtual Reply cancelDraft(std::int64_t tg_id, const std::string& draft_id) = 0;
    // The reminder queue (FR-14): {"items": [Reminder]} claimed for sending,
    // and the acknowledgement of a delivered one.
    virtual Reply dueReminders(int limit) = 0;
    virtual Reply reminderSent(const std::string& reminder_id) = 0;
};

}  // namespace vdaily::tgbot::backend
