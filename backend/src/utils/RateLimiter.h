#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <unordered_map>

namespace vdaily::utils {

// At most `limit` events per key per minute (fixed one-minute windows),
// in memory. Guards the expensive or personal endpoints per Telegram user;
// one backend process, so no shared store is needed in the MVP.
class RateLimiter {
   public:
    using Clock = std::function<std::chrono::steady_clock::time_point()>;

    explicit RateLimiter(int per_minute, Clock clock = std::chrono::steady_clock::now)
        : limit_(per_minute), clock_(std::move(clock)) {}

    // Counts one event for `key`; false when the key is over its limit.
    // A limit of 0 or less disables the check.
    bool allow(std::int64_t key);

   private:
    struct Window {
        std::chrono::steady_clock::time_point start;
        int count{0};
    };

    int limit_;
    Clock clock_;
    std::mutex mutex_;
    std::unordered_map<std::int64_t, Window> windows_;
};

}  // namespace vdaily::utils
