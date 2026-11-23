#pragma once

#include <chrono>
#include <string>
#include <vector>

namespace vdaily::config {

// Process-wide settings read once from the environment at startup. Secrets
// never live in config.json; Drogon's config file does not expand ${ENV}.
struct AppConfig {
    // PostgreSQL. Registered in main.cc; Drogon's config.json cannot read env.
    std::string db_host{"127.0.0.1"};
    int db_port{5432};
    std::string db_name{"vdaily"};
    std::string db_user{"vdaily"};
    std::string db_password;
    int db_connections{4};

    // Shared secret the tgbot sends in X-Internal-Token to /v1/internal/*.
    // Empty disables the internal API (503).
    std::string internal_api_secret;

    // Bot token, used ONLY as the HMAC key to verify Mini App initData
    // (NFR-09). The backend never calls api.telegram.org.
    std::string telegram_bot_token;

    // How old a Mini App initData (auth_date) may be before it is rejected.
    std::chrono::seconds miniapp_auth_max_age{24 * 60 * 60};

    // Origins allowed to call /v1/app/* from the browser (Mini App host).
    // Empty means the reverse proxy owns CORS.
    std::vector<std::string> cors_allowed_origins;

    static void load();
    static const AppConfig& instance();
};

}  // namespace vdaily::config
