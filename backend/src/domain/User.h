#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace vdaily::domain {

// A V.DAILY user, created by the bot's /start (FR-01).
struct User {
    std::string id;  // UUID
    std::int64_t tg_id{0};
    std::optional<std::string> first_name;
    // IANA zone name; empty until the user picks one (FR-25).
    std::optional<std::string> timezone;
    std::string created_at;  // RFC 3339, UTC
};

// Profile fields Telegram gives the bot on every update.
struct TelegramProfile {
    std::int64_t tg_id{0};
    std::optional<std::string> username;
    std::optional<std::string> first_name;
    std::optional<std::string> language_code;
};

// Shape check of an IANA zone name ("Europe/Moscow", "UTC"). Whether the zone
// exists is checked against the database's tz list (UsersRepository).
bool looksLikeTimezone(const std::string& name);

}  // namespace vdaily::domain
