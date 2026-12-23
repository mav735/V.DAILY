#include "config/BotConfig.h"

#include <cstdlib>
#include <stdexcept>

namespace vdaily::tgbot::config {

namespace {

std::string envOr(const char* name, std::string fallback = {}) {
    const char* v = std::getenv(name);
    return (v != nullptr && *v != '\0') ? std::string(v) : fallback;
}

long long envPositive(const char* name, long long fallback) {
    const std::string v = envOr(name);
    if (v.empty()) return fallback;
    std::size_t used = 0;
    long long n = 0;
    try {
        n = std::stoll(v, &used);
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string(name) + " must be a positive integer");
    }
    if (used != v.size() || n <= 0) throw std::invalid_argument(std::string(name) + " must be a positive integer");
    return n;
}

}  // namespace

BotConfig BotConfig::fromEnv() {
    BotConfig cfg;
    cfg.telegram_bot_token = envOr("TELEGRAM_BOT_TOKEN");
    if (cfg.telegram_bot_token.empty()) throw std::invalid_argument("TELEGRAM_BOT_TOKEN is required");
    cfg.internal_api_secret = envOr("INTERNAL_API_SECRET");
    if (cfg.internal_api_secret.empty()) throw std::invalid_argument("INTERNAL_API_SECRET is required");
    cfg.telegram_api_url = envOr("TELEGRAM_API_URL", cfg.telegram_api_url);
    cfg.backend_url = envOr("BACKEND_URL", cfg.backend_url);
    cfg.miniapp_url = envOr("MINIAPP_URL");
    // Telegram opens Mini Apps over HTTPS only.
    if (!cfg.miniapp_url.empty() && cfg.miniapp_url.rfind("https://", 0) != 0) {
        throw std::invalid_argument("MINIAPP_URL must start with https://");
    }
    cfg.getupdates_timeout_seconds =
        static_cast<int>(envPositive("GETUPDATES_TIMEOUT_SECONDS", cfg.getupdates_timeout_seconds));
    cfg.max_voice_bytes = envPositive("MAX_VOICE_BYTES", cfg.max_voice_bytes);
    cfg.reminder_poll_seconds = static_cast<int>(envPositive("REMINDER_POLL_SECONDS", cfg.reminder_poll_seconds));
    return cfg;
}

}  // namespace vdaily::tgbot::config
