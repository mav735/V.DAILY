#include "config/AppConfig.h"

#include <cstdlib>
#include <stdexcept>
#include <string>

namespace vdaily::config {

namespace {

AppConfig g_config;

std::string envOr(const char* name, std::string fallback = {}) {
    const char* v = std::getenv(name);
    return v ? std::string(v) : fallback;
}

std::vector<std::string> splitCsv(const std::string& csv) {
    std::vector<std::string> out;
    std::string item;
    for (char c : csv) {
        if (c == ',') {
            if (!item.empty()) out.push_back(item);
            item.clear();
        } else if (c != ' ') {
            item.push_back(c);
        }
    }
    if (!item.empty()) out.push_back(item);
    return out;
}

}  // namespace

void AppConfig::load() {
    AppConfig cfg;
    cfg.internal_api_secret = envOr("INTERNAL_API_SECRET");
    cfg.telegram_bot_token = envOr("TELEGRAM_BOT_TOKEN");
    if (const auto age = envOr("MINIAPP_AUTH_MAX_AGE_SECONDS"); !age.empty()) {
        const long seconds = std::stol(age);
        if (seconds <= 0) throw std::invalid_argument("MINIAPP_AUTH_MAX_AGE_SECONDS must be positive");
        cfg.miniapp_auth_max_age = std::chrono::seconds(seconds);
    }
    cfg.cors_allowed_origins = splitCsv(envOr("CORS_ALLOWED_ORIGINS"));
    g_config = std::move(cfg);
}

const AppConfig& AppConfig::instance() { return g_config; }

}  // namespace vdaily::config
