#include <drogon/drogon_test.h>
#include <drogon/utils/Utilities.h>

#include <chrono>
#include <string>

#include "auth/TelegramInitData.h"

using vdaily::auth::InitDataError;
using vdaily::auth::signInitData;
using vdaily::auth::verifyInitData;

namespace {

constexpr const char* kToken = "123456:TEST-token";
constexpr long long kAuthDate = 1795000000;
const auto kNow = std::chrono::system_clock::time_point(std::chrono::seconds(kAuthDate + 60));
constexpr auto kMaxAge = std::chrono::hours(24);
const std::string kUserJson = R"({"id":42,"first_name":"Андрей","username":"andrey","language_code":"ru"})";

// Builds initData the way Telegram does: sorted data-check-string, signed,
// then every value URL-encoded in the query.
std::string makeInitData(long long auth_date = kAuthDate, const std::string& user = kUserJson,
                         const char* token = kToken) {
    const std::string date = std::to_string(auth_date);
    const std::string check = "auth_date=" + date + "\nquery_id=AAE1\nuser=" + user;
    return "query_id=AAE1&user=" + drogon::utils::urlEncodeComponent(user) + "&auth_date=" + date +
           "&hash=" + signInitData(check, token);
}

}  // namespace

DROGON_TEST(init_data_valid_signature_yields_user) {
    const auto r = verifyInitData(makeInitData(), kToken, kNow, kMaxAge);
    REQUIRE(r.error == InitDataError::None);
    REQUIRE(r.user.has_value());
    CHECK(r.user->id == 42);
    CHECK(r.user->username == "andrey");
    CHECK(r.user->first_name == "Андрей");
    CHECK(r.user->language_code == "ru");
}

DROGON_TEST(init_data_signed_with_other_token_is_rejected) {
    const auto r = verifyInitData(makeInitData(kAuthDate, kUserJson, "999:other"), kToken, kNow, kMaxAge);
    CHECK(r.error == InitDataError::BadHash);
    CHECK(!r.user.has_value());
}

DROGON_TEST(init_data_with_modified_user_is_rejected) {
    // NFR-09: B swaps the user id inside a valid initData.
    std::string data = makeInitData();
    const auto pos = data.find("%3A42");
    REQUIRE(pos != std::string::npos);
    data.replace(pos, 5, "%3A43");
    CHECK(verifyInitData(data, kToken, kNow, kMaxAge).error == InitDataError::BadHash);
}

DROGON_TEST(init_data_expired_or_from_future_is_rejected) {
    const long long old_date = kAuthDate - 2 * 24 * 3600;
    CHECK(verifyInitData(makeInitData(old_date), kToken, kNow, kMaxAge).error == InitDataError::Expired);
    const long long future_date = kAuthDate + 3600;
    CHECK(verifyInitData(makeInitData(future_date), kToken, kNow, kMaxAge).error == InitDataError::Expired);
}

DROGON_TEST(init_data_malformed_inputs) {
    CHECK(verifyInitData("", kToken, kNow, kMaxAge).error == InitDataError::Missing);
    CHECK(verifyInitData("garbage", kToken, kNow, kMaxAge).error == InitDataError::Malformed);
    CHECK(verifyInitData("auth_date=1&user=x", kToken, kNow, kMaxAge).error == InitDataError::Malformed);
    CHECK(verifyInitData("hash=a&hash=b&auth_date=1", kToken, kNow, kMaxAge).error == InitDataError::Malformed);
}

DROGON_TEST(init_data_empty_bot_token_never_verifies) {
    const std::string date = std::to_string(kAuthDate);
    const std::string check = "auth_date=" + date + "\nuser=" + kUserJson;
    const std::string data = "user=" + drogon::utils::urlEncodeComponent(kUserJson) + "&auth_date=" + date +
                             "&hash=" + signInitData(check, "");
    CHECK(verifyInitData(data, "", kNow, kMaxAge).error == InitDataError::BadHash);
}

DROGON_TEST(init_data_without_user_is_rejected) {
    const std::string date = std::to_string(kAuthDate);
    const std::string data = "auth_date=" + date + "&hash=" + signInitData("auth_date=" + date, kToken);
    CHECK(verifyInitData(data, kToken, kNow, kMaxAge).error == InitDataError::NoUser);
}
