#include "services/UserService.h"

namespace vdaily::services {

drogon::Task<repositories::UsersRepository::StartResult> UserService::start(domain::TelegramProfile profile) {
    co_return co_await users_.upsertOnStart(std::move(profile));
}

drogon::Task<std::optional<domain::User>> UserService::find(std::int64_t tg_id) {
    co_return co_await users_.findByTgId(tg_id);
}

drogon::Task<UserService::TimezoneResult> UserService::setTimezone(std::int64_t tg_id, std::string timezone) {
    if (!domain::looksLikeTimezone(timezone)) co_return TimezoneResult{TimezoneOutcome::InvalidTimezone, {}};
    const bool known = co_await users_.timezoneExists(timezone);
    if (!known) co_return TimezoneResult{TimezoneOutcome::InvalidTimezone, {}};
    auto user = co_await users_.setTimezone(tg_id, std::move(timezone));
    if (!user) co_return TimezoneResult{TimezoneOutcome::UserNotFound, {}};
    co_return TimezoneResult{TimezoneOutcome::Updated, std::move(user)};
}

}  // namespace vdaily::services
