#include "auth/TelegramInitData.h"

#include <drogon/utils/Utilities.h>
#include <json/json.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>

#include <algorithm>
#include <array>
#include <map>
#include <memory>

namespace vdaily::auth {

namespace {

using Digest = std::array<unsigned char, 32>;

Digest hmacSha256(std::string_view key, std::string_view data) {
    Digest out{};
    unsigned int len = 0;
    HMAC(EVP_sha256(), key.data(), static_cast<int>(key.size()),
         reinterpret_cast<const unsigned char*>(data.data()), data.size(), out.data(), &len);
    return out;
}

std::string toHex(const Digest& d) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string s;
    s.reserve(d.size() * 2);
    for (unsigned char b : d) {
        s.push_back(kHex[b >> 4]);
        s.push_back(kHex[b & 0x0f]);
    }
    return s;
}

// Splits "a=1&b=2" into a sorted map of URL-decoded pairs. Returns false on a
// pair without '=' or a duplicated key.
bool parseQuery(std::string_view query, std::map<std::string, std::string>& out) {
    while (!query.empty()) {
        const auto amp = query.find('&');
        const auto pair = query.substr(0, amp);
        query = (amp == std::string_view::npos) ? std::string_view{} : query.substr(amp + 1);
        if (pair.empty()) continue;
        const auto eq = pair.find('=');
        if (eq == std::string_view::npos) return false;
        auto key = drogon::utils::urlDecode(pair.substr(0, eq));
        auto value = drogon::utils::urlDecode(pair.substr(eq + 1));
        if (!out.emplace(std::move(key), std::move(value)).second) return false;
    }
    return true;
}

std::optional<TelegramUser> parseUser(const std::string& json) {
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    if (!reader->parse(json.data(), json.data() + json.size(), &root, &errs)) return std::nullopt;
    if (!root.isObject() || !root["id"].isIntegral()) return std::nullopt;
    TelegramUser user;
    user.id = root["id"].asInt64();
    if (user.id <= 0) return std::nullopt;
    user.username = root.get("username", "").asString();
    user.first_name = root.get("first_name", "").asString();
    user.language_code = root.get("language_code", "").asString();
    return user;
}

}  // namespace

std::string signInitData(std::string_view data_check_string, std::string_view bot_token) {
    const Digest secret = hmacSha256("WebAppData", bot_token);
    const std::string_view secret_view(reinterpret_cast<const char*>(secret.data()), secret.size());
    return toHex(hmacSha256(secret_view, data_check_string));
}

InitDataResult verifyInitData(std::string_view init_data,
                              std::string_view bot_token,
                              std::chrono::system_clock::time_point now,
                              std::chrono::seconds max_age) {
    if (init_data.empty()) return {std::nullopt, InitDataError::Missing};

    std::map<std::string, std::string> fields;
    if (!parseQuery(init_data, fields)) return {std::nullopt, InitDataError::Malformed};

    const auto hash_it = fields.find("hash");
    const auto date_it = fields.find("auth_date");
    if (hash_it == fields.end() || date_it == fields.end()) {
        return {std::nullopt, InitDataError::Malformed};
    }
    const std::string received_hash = hash_it->second;
    fields.erase(hash_it);

    std::string check;
    for (const auto& [key, value] : fields) {
        if (!check.empty()) check.push_back('\n');
        check.append(key).push_back('=');
        check.append(value);
    }

    // An empty token would make every signature forgeable by anyone.
    if (bot_token.empty()) return {std::nullopt, InitDataError::BadHash};
    const std::string expected = signInitData(check, bot_token);
    if (received_hash.size() != expected.size() ||
        CRYPTO_memcmp(received_hash.data(), expected.data(), expected.size()) != 0) {
        return {std::nullopt, InitDataError::BadHash};
    }

    long long auth_date = 0;
    try {
        std::size_t used = 0;
        auth_date = std::stoll(date_it->second, &used);
        if (used != date_it->second.size()) return {std::nullopt, InitDataError::Malformed};
    } catch (const std::exception&) {
        return {std::nullopt, InitDataError::Malformed};
    }
    const auto issued = std::chrono::system_clock::time_point(std::chrono::seconds(auth_date));
    // A small allowance for clock skew between Telegram and this host.
    constexpr auto kSkew = std::chrono::minutes(1);
    if (issued > now + kSkew || now - issued > max_age) {
        return {std::nullopt, InitDataError::Expired};
    }

    const auto user_it = fields.find("user");
    if (user_it == fields.end()) return {std::nullopt, InitDataError::NoUser};
    auto user = parseUser(user_it->second);
    if (!user) return {std::nullopt, InitDataError::NoUser};
    return {std::move(user), InitDataError::None};
}

}  // namespace vdaily::auth
