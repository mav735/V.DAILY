#pragma once

#include <drogon/HttpFilter.h>

#include <cstdint>

namespace vdaily::filters {

// Guards /v1/app/* (NFR-08, NFR-09). The Mini App sends its raw initData as
//   Authorization: tma <Telegram.WebApp.initData>
// The filter verifies the signature and stores the caller's Telegram id in the
// request attributes; handlers read it with MiniAppAuthFilter::telegramId(req)
// and never trust an id from the URL or body.
class MiniAppAuthFilter : public drogon::HttpFilter<MiniAppAuthFilter> {
   public:
    static constexpr const char* kTelegramIdAttr = "tg_user_id";

    void doFilter(const drogon::HttpRequestPtr& req,
                  drogon::FilterCallback&& fcb,
                  drogon::FilterChainCallback&& fccb) override;

    static std::int64_t telegramId(const drogon::HttpRequestPtr& req);
};

}  // namespace vdaily::filters
