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

int envInt(const char* name, int fallback) {
    const std::string v = envOr(name);
    if (v.empty()) return fallback;
    std::size_t used = 0;
    int n = 0;
    try {
        n = std::stoi(v, &used);
    } catch (const std::exception&) {
        throw std::invalid_argument(std::string(name) + " must be an integer");
    }
    if (used != v.size()) throw std::invalid_argument(std::string(name) + " must be an integer");
    return n;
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
    cfg.db_host = envOr("DB_HOST", cfg.db_host);
    cfg.db_port = envInt("DB_PORT", cfg.db_port);
    cfg.db_name = envOr("DB_NAME", cfg.db_name);
    cfg.db_user = envOr("DB_USER", cfg.db_user);
    cfg.db_password = envOr("DB_PASSWORD");
    cfg.db_connections = envInt("DB_CONNECTIONS", cfg.db_connections);
    if (cfg.db_connections <= 0) throw std::invalid_argument("DB_CONNECTIONS must be positive");
    cfg.internal_api_secret = envOr("INTERNAL_API_SECRET");
    // A guessable secret opens every user's data to anyone who reaches the port.
    if (!cfg.internal_api_secret.empty() && cfg.internal_api_secret.size() < kMinSecretLength) {
        throw std::invalid_argument("INTERNAL_API_SECRET must be at least 24 characters (openssl rand -hex 32)");
    }
    cfg.telegram_bot_token = envOr("TELEGRAM_BOT_TOKEN");
    if (const auto age = envOr("MINIAPP_AUTH_MAX_AGE_SECONDS"); !age.empty()) {
        const long seconds = std::stol(age);
        if (seconds <= 0) throw std::invalid_argument("MINIAPP_AUTH_MAX_AGE_SECONDS must be positive");
        cfg.miniapp_auth_max_age = std::chrono::seconds(seconds);
    }
    cfg.drafts_per_minute = envInt("DRAFTS_PER_MINUTE", cfg.drafts_per_minute);
    cfg.miniapp_requests_per_minute = envInt("MINIAPP_REQUESTS_PER_MINUTE", cfg.miniapp_requests_per_minute);
    const int purge = envInt("DRAFT_PURGE_INTERVAL_SECONDS", static_cast<int>(cfg.draft_purge_interval.count()));
    if (purge <= 0) throw std::invalid_argument("DRAFT_PURGE_INTERVAL_SECONDS must be positive");
    cfg.draft_purge_interval = std::chrono::seconds(purge);
    cfg.stt_url = envOr("STT_URL", cfg.stt_url);
    const int stt_timeout = envInt("STT_TIMEOUT_SECONDS", static_cast<int>(cfg.stt_timeout.count()));
    if (stt_timeout <= 0) throw std::invalid_argument("STT_TIMEOUT_SECONDS must be positive");
    cfg.stt_timeout = std::chrono::seconds(stt_timeout);
    cfg.llm_url = envOr("LLM_URL", cfg.llm_url);
    if (cfg.llm_url.rfind("http://", 0) != 0 && cfg.llm_url.rfind("https://", 0) != 0) {
        throw std::invalid_argument("LLM_URL must start with http:// or https://");
    }
    cfg.llm_model = envOr("LLM_MODEL", cfg.llm_model);
    if (cfg.llm_model.empty()) throw std::invalid_argument("LLM_MODEL must not be empty");
    cfg.llm_api_key = envOr("LLM_API_KEY");
    const int llm_timeout = envInt("LLM_TIMEOUT_SECONDS", static_cast<int>(cfg.llm_timeout.count()));
    if (llm_timeout <= 0) throw std::invalid_argument("LLM_TIMEOUT_SECONDS must be positive");
    cfg.llm_timeout = std::chrono::seconds(llm_timeout);
    if (const auto thinking = envOr("LLM_THINKING"); thinking == "on" || thinking == "off") {
        cfg.llm_thinking = thinking == "on";
    } else if (!thinking.empty()) {
        throw std::invalid_argument("LLM_THINKING must be on, off or unset");
    }
    cfg.cors_allowed_origins = splitCsv(envOr("CORS_ALLOWED_ORIGINS"));
    g_config = std::move(cfg);
}

const AppConfig& AppConfig::instance() { return g_config; }

}  // namespace vdaily::config
