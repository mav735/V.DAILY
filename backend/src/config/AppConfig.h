#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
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
    // Empty disables the internal API (503); a short one refuses to start.
    std::string internal_api_secret;

    // Bot token, used ONLY as the HMAC key to verify Mini App initData
    // (NFR-09). The backend never calls api.telegram.org.
    std::string telegram_bot_token;

    // How old a Mini App initData (auth_date) may be before it is rejected.
    std::chrono::seconds miniapp_auth_max_age{24 * 60 * 60};

    // Per Telegram user and minute: new drafts (text or voice, each one
    // costs speech recognition / extraction) and Mini App requests. 0 = off.
    int drafts_per_minute{20};
    int miniapp_requests_per_minute{120};

    // How often undecided drafts past expires_at are deleted (their text is
    // personal data that was never confirmed).
    std::chrono::seconds draft_purge_interval{600};

    // Speech recognition service (stt/, I04) and how long to wait for it.
    // NFR-02 gives a voice message 20 s for recognition and extraction.
    std::string stt_url{"http://stt:8000"};
    std::chrono::seconds stt_timeout{15};

    // Entry extraction (I05): an OpenAI-compatible chat completions API.
    // The demo runs a local Qwen on sancock (basalt behind a relay on the
    // docker bridge); a hosted provider is the same three variables.
    std::string llm_url{"http://172.17.0.1:18082/v1"};
    std::string llm_model{"qwen4"};
    std::string llm_api_key;
    // Measured 0.2-0.7 s without thinking; the cap leaves room for a busy
    // server while voice stays inside NFR-02 most of the time.
    std::chrono::seconds llm_timeout{10};
    // LLM_THINKING=on|off sends enable_thinking; unset leaves it out.
    std::optional<bool> llm_thinking;

    // Origins allowed to call /v1/app/* from the browser (Mini App host).
    // Empty means the reverse proxy owns CORS.
    std::vector<std::string> cors_allowed_origins;

    static constexpr std::size_t kMinSecretLength = 24;

    // Throws std::invalid_argument naming the bad variable.
    static void load();
    static const AppConfig& instance();
};

}  // namespace vdaily::config
