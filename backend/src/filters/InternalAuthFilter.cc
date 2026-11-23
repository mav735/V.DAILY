#include "filters/InternalAuthFilter.h"

#include <openssl/crypto.h>

#include "config/AppConfig.h"
#include "utils/ErrorResponse.h"

namespace vdaily::filters {

void InternalAuthFilter::doFilter(const drogon::HttpRequestPtr& req,
                                  drogon::FilterCallback&& fcb,
                                  drogon::FilterChainCallback&& fccb) {
    const auto& expected = config::AppConfig::instance().internal_api_secret;
    if (expected.empty()) {
        fcb(utils::makeError(drogon::k503ServiceUnavailable, "INTERNAL_DISABLED",
                             "Internal API is disabled. Set INTERNAL_API_SECRET to enable."));
        return;
    }
    const auto& got = req->getHeader("X-Internal-Token");
    const bool match = got.size() == expected.size() &&
                       CRYPTO_memcmp(got.data(), expected.data(), expected.size()) == 0;
    if (!match) {
        fcb(utils::makeError(drogon::k401Unauthorized, "UNAUTHORIZED",
                             "Valid X-Internal-Token header required."));
        return;
    }
    fccb();
}

}  // namespace vdaily::filters
