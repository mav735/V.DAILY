#pragma once

#include <drogon/HttpFilter.h>

namespace vdaily::filters {

// Guards /v1/internal/*: only the tgbot, holding INTERNAL_API_SECRET, may call
// them. The header is X-Internal-Token; comparison is constant-time.
class InternalAuthFilter : public drogon::HttpFilter<InternalAuthFilter> {
   public:
    void doFilter(const drogon::HttpRequestPtr& req,
                  drogon::FilterCallback&& fcb,
                  drogon::FilterChainCallback&& fccb) override;
};

}  // namespace vdaily::filters
