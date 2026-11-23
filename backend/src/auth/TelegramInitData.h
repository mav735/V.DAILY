#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vdaily::auth {

// Telegram user identified by a verified Mini App launch (NFR-08, NFR-09).
struct TelegramUser {
    std::int64_t id{0};
    std::string username;
    std::string first_name;
    std::string language_code;
};

enum class InitDataError {
    None,
    Missing,    // empty initData
    Malformed,  // not a query string, or no hash / auth_date
    BadHash,    // HMAC does not match: forged or modified
    Expired,    // auth_date older than max_age, or in the future
    NoUser,     // signed, but without a usable `user` object
};

struct InitDataResult {
    std::optional<TelegramUser> user;
    InitDataError error{InitDataError::None};
};

// Verifies the raw `Telegram.WebApp.initData` string the Mini App sends.
//
// Algorithm from https://core.telegram.org/bots/webapps#validating-data-received-via-the-mini-app:
//   secret = HMAC_SHA256(key = "WebAppData", data = bot_token)
//   hash   = hex(HMAC_SHA256(key = secret, data = data_check_string))
// where data_check_string is every field except `hash`, as "key=value",
// sorted by key and joined with '\n'. The hash is compared in constant time.
InitDataResult verifyInitData(std::string_view init_data,
                              std::string_view bot_token,
                              std::chrono::system_clock::time_point now,
                              std::chrono::seconds max_age);

// Same HMAC, exposed for tests and tooling that need to sign initData.
std::string signInitData(std::string_view data_check_string, std::string_view bot_token);

}  // namespace vdaily::auth
