#pragma once

#include <cstdint>
#include <string>

namespace vdaily::tgbot::config {

// Settings from the environment, read once at startup.
struct BotConfig {
    std::string telegram_bot_token;                         // TELEGRAM_BOT_TOKEN, required
    std::string telegram_api_url{"https://api.telegram.org"};  // TELEGRAM_API_URL
    std::string backend_url{"http://backend:8080"};          // BACKEND_URL
    std::string internal_api_secret;                        // INTERNAL_API_SECRET, required
    std::string miniapp_url;                                // MINIAPP_URL, https, optional
    int getupdates_timeout_seconds{50};                     // GETUPDATES_TIMEOUT_SECONDS
    std::int64_t max_voice_bytes{1'500'000};                // MAX_VOICE_BYTES
    int reminder_poll_seconds{15};                          // REMINDER_POLL_SECONDS

    // Throws std::invalid_argument naming the bad variable.
    static BotConfig fromEnv();
};

}  // namespace vdaily::tgbot::config
