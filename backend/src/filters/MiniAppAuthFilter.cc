#include "filters/MiniAppAuthFilter.h"

#include <chrono>
#include <string_view>

#include "auth/TelegramInitData.h"
#include "config/AppConfig.h"
#include "utils/ErrorResponse.h"

namespace vdaily::filters {

void MiniAppAuthFilter::doFilter(const drogon::HttpRequestPtr& req,
                                 drogon::FilterCallback&& fcb,
                                 drogon::FilterChainCallback&& fccb) {
    const auto& cfg = config::AppConfig::instance();
    if (cfg.telegram_bot_token.empty()) {
        fcb(utils::makeError(drogon::k503ServiceUnavailable, "MINIAPP_DISABLED",
                             "Mini App API is disabled. Set TELEGRAM_BOT_TOKEN to enable."));
        return;
    }

    constexpr std::string_view kScheme = "tma ";
    const std::string& header = req->getHeader("Authorization");
    if (header.size() <= kScheme.size() || std::string_view(header).substr(0, kScheme.size()) != kScheme) {
        fcb(utils::makeError(drogon::k401Unauthorized, "UNAUTHORIZED",
                             "Authorization: tma <initData> header required."));
        return;
    }

    const auto result = auth::verifyInitData(std::string_view(header).substr(kScheme.size()),
                                             cfg.telegram_bot_token,
                                             std::chrono::system_clock::now(),
                                             cfg.miniapp_auth_max_age);
    if (!result.user) {
        const bool expired = result.error == auth::InitDataError::Expired;
        fcb(utils::makeError(drogon::k401Unauthorized,
                             expired ? "INIT_DATA_EXPIRED" : "UNAUTHORIZED",
                             expired ? "Mini App session expired, reopen the app."
                                     : "Invalid Mini App initData."));
        return;
    }

    req->attributes()->insert(kTelegramIdAttr, result.user->id);
    fccb();
}

std::int64_t MiniAppAuthFilter::telegramId(const drogon::HttpRequestPtr& req) {
    return req->attributes()->get<std::int64_t>(kTelegramIdAttr);
}

}  // namespace vdaily::filters
