#include "utils/RateLimiter.h"

namespace vdaily::utils {

namespace {

constexpr auto kWindow = std::chrono::minutes(1);
// Past this many keys, finished windows are dropped so memory stays bounded.
constexpr std::size_t kSweepAbove = 10'000;

}  // namespace

bool RateLimiter::allow(std::int64_t key) {
    if (limit_ <= 0) return true;
    const auto now = clock_();
    std::lock_guard lock(mutex_);
    if (windows_.size() > kSweepAbove) {
        std::erase_if(windows_, [&](const auto& kv) { return now - kv.second.start >= kWindow; });
    }
    Window& w = windows_[key];
    if (w.count == 0 || now - w.start >= kWindow) {
        w.start = now;
        w.count = 0;
    }
    if (w.count >= limit_) return false;
    ++w.count;
    return true;
}

}  // namespace vdaily::utils
