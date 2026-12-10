#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "domain/User.h"

namespace vdaily::repositories {

// SQL for `users` (FR-01, FR-25). Users are looked up by Telegram id only.
class UsersRepository {
   public:
    explicit UsersRepository(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    struct StartResult {
        domain::User user;
        bool created{false};
    };

    // Inserts the user or refreshes the Telegram profile fields. A new user
    // gets a `first_contact` analytics event in the same statement (FR-24).
    drogon::Task<StartResult> upsertOnStart(domain::TelegramProfile profile);

    drogon::Task<std::optional<domain::User>> findByTgId(std::int64_t tg_id);

    // Sets the zone; nullopt when the user does not exist.
    drogon::Task<std::optional<domain::User>> setTimezone(std::int64_t tg_id, std::string timezone);

    // Whether PostgreSQL's tz database knows the zone name.
    drogon::Task<bool> timezoneExists(std::string timezone);

    // The current local date (YYYY-MM-DD) and time (HH:MM) in a known zone,
    // from PostgreSQL's clock and tz database.
    struct LocalClock {
        std::string date;
        std::string time;
    };
    drogon::Task<LocalClock> localClock(std::string timezone);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::repositories
