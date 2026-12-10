#pragma once

#include "utils/RateLimiter.h"

namespace vdaily::utils {

// Process-wide limiters, sized from AppConfig on first use.
RateLimiter& draftsLimiter();   // POST /v1/internal/drafts[/voice], per tg_id
RateLimiter& miniAppLimiter();  // /v1/app/*, per tg_id

}  // namespace vdaily::utils
