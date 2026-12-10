#pragma once

#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <optional>
#include <string>

#include "domain/User.h"
#include "repositories/UsersRepository.h"

namespace vdaily::services {

// User lifecycle: /start (FR-01), timezone choice (FR-25), Mini App profile (FR-20).
class UserService {
   public:
    explicit UserService(repositories::UsersRepository users) : users_(std::move(users)) {}

    drogon::Task<repositories::UsersRepository::StartResult> start(domain::TelegramProfile profile);

    drogon::Task<std::optional<domain::User>> find(std::int64_t tg_id);

    enum class TimezoneOutcome { Updated, InvalidTimezone, UserNotFound };
    struct TimezoneResult {
        TimezoneOutcome outcome{TimezoneOutcome::Updated};
        std::optional<domain::User> user;
    };

    // Accepts only zones known to the tz database ("Europe/Moscow"); a UTC
    // offset alone cannot follow daylight saving rules.
    drogon::Task<TimezoneResult> setTimezone(std::int64_t tg_id, std::string timezone);

   private:
    repositories::UsersRepository users_;
};

}  // namespace vdaily::services
