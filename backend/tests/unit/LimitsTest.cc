#include <drogon/drogon_test.h>

#include <chrono>
#include <string>

#include "domain/MessageLimit.h"
#include "utils/RateLimiter.h"

using namespace vdaily;
using domain::checkMessage;
using domain::MessageCheck;

namespace {

std::string repeat(const std::string& unit, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += unit;
    return out;
}

}  // namespace

DROGON_TEST(message_limit_counts_characters_not_bytes) {
    // FR-27 acceptance: 1000 passes, 1001 is refused, spaces included.
    CHECK(checkMessage(repeat("я", 1000)) == MessageCheck::Ok);
    CHECK(checkMessage(repeat("я", 1001)) == MessageCheck::TooLong);
    CHECK(checkMessage(repeat("a b", 333) + " ") == MessageCheck::Ok);  // 1000 with spaces
    CHECK(checkMessage(repeat("a b", 334)) == MessageCheck::TooLong);   // 1002
    CHECK(checkMessage(repeat("😀", 1000)) == MessageCheck::Ok);        // 4 bytes each
    CHECK(checkMessage(repeat("😀", 1001)) == MessageCheck::TooLong);
    CHECK(domain::utf8Length("ёлка").value_or(0) == 4);
}

DROGON_TEST(message_limit_empty_and_invalid) {
    CHECK(checkMessage("") == MessageCheck::Empty);
    CHECK(checkMessage(" \n\t ") == MessageCheck::Empty);
    CHECK(checkMessage("\xC3") == MessageCheck::InvalidUtf8);              // truncated
    CHECK(checkMessage("\xC0\xAF") == MessageCheck::InvalidUtf8);          // overlong '/'
    CHECK(checkMessage("\xED\xA0\x80") == MessageCheck::InvalidUtf8);      // surrogate
    CHECK(checkMessage("\xF4\x90\x80\x80") == MessageCheck::InvalidUtf8);  // > U+10FFFF
}

DROGON_TEST(rate_limiter_windows_per_key) {
    auto now = std::chrono::steady_clock::time_point{};
    utils::RateLimiter limiter(3, [&] { return now; });
    CHECK(limiter.allow(1));
    CHECK(limiter.allow(1));
    CHECK(limiter.allow(1));
    CHECK(!limiter.allow(1));
    CHECK(limiter.allow(2));  // other users are not affected
    now += std::chrono::seconds(59);
    CHECK(!limiter.allow(1));
    now += std::chrono::seconds(1);
    CHECK(limiter.allow(1));  // a new minute

    utils::RateLimiter off(0);
    for (int i = 0; i < 100; ++i) CHECK(off.allow(1));
}
