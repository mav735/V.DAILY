#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <memory>
#include <string>

namespace vdaily::repositories {

// SQL for product analytics events (FR-24): what M-01..M-04 are computed from
// by scripts/metrics.sql. Never holds message text. 'first_contact' is
// written by UsersRepository together with the user.
class AnalyticsRepository {
   public:
    explicit AnalyticsRepository(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    enum class ItemEvent {
        Proposed,   // shown to the user (M-03 denominator)
        Edited,     // changed by the user; items they did not change are skipped (M-03)
        Confirmed,  // «Сохранить» pressed (M-04 denominator)
        Saved,      // the entry exists (M-01..M-04)
        Cancelled,  // dropped by the user
    };

    // One event for each item of the draft from `from_position` on. An item
    // gets an event of each kind once: repeating the call adds nothing.
    drogon::Task<void> recordItems(std::string user_id, std::string draft_id, ItemEvent event, int from_position = 0);

    // A message that ended without a draft to review: recognition or
    // extraction failed. `source` is "text" or "voice".
    drogon::Task<void> recordFailure(std::string user_id, std::string source);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::repositories
