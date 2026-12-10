#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>
#include <json/json.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace vdaily::services {

// Read side of the Mini App screens (FR-21..FR-23). Only the signed-in user's
// entries are ever read (NFR-08).
class EntriesService {
   public:
    explicit EntriesService(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    // Longest range of the calendar and finance screens (docs/api/openapi.yaml).
    static constexpr long kMaxRangeDays = 62;

    enum class Error { None, UserNotFound, BadRange };

    struct View {
        Error error{Error::None};
        Json::Value body;  // DayView, {items} or {items, totals}
    };

    // `date` defaults to today in the user's timezone.
    drogon::Task<View> today(std::int64_t tg_id, std::optional<std::string> date);
    drogon::Task<View> calendar(std::int64_t tg_id, std::string from, std::string to);
    drogon::Task<View> expenses(std::int64_t tg_id, std::string from, std::string to);

    // Both ISO dates, from <= to, at most kMaxRangeDays days inclusive.
    static bool validRange(const std::string& from, const std::string& to);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::services
