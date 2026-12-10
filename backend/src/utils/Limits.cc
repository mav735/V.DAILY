#include "utils/Limits.h"

#include "config/AppConfig.h"

namespace vdaily::utils {

RateLimiter& draftsLimiter() {
    static RateLimiter limiter(config::AppConfig::instance().drafts_per_minute);
    return limiter;
}

RateLimiter& miniAppLimiter() {
    static RateLimiter limiter(config::AppConfig::instance().miniapp_requests_per_minute);
    return limiter;
}

}  // namespace vdaily::utils
