#include "repositories/UsersRepository.h"

namespace vdaily::repositories {

namespace {

// Column list shared by every query that returns a user.
constexpr const char* kUserColumns =
    "id::text, tg_id, first_name, timezone, "
    "to_char(created_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS created_at";

std::optional<std::string> nullableText(const drogon::orm::Row& row, const char* column) {
    if (row[column].isNull()) return std::nullopt;
    return row[column].as<std::string>();
}

domain::User toUser(const drogon::orm::Row& row) {
    domain::User u;
    u.id = row["id"].as<std::string>();
    u.tg_id = row["tg_id"].as<std::int64_t>();
    u.first_name = nullableText(row, "first_name");
    u.timezone = nullableText(row, "timezone");
    u.created_at = row["created_at"].as<std::string>();
    return u;
}

}  // namespace

drogon::Task<UsersRepository::StartResult> UsersRepository::upsertOnStart(domain::TelegramProfile profile) {
    // xmax = 0 only for a freshly inserted row: tells insert from update.
    const std::string sql = std::string(
        "WITH u AS ("
        "  INSERT INTO users (tg_id, tg_username, first_name, language_code) VALUES ($1, $2, $3, $4)"
        "  ON CONFLICT (tg_id) DO UPDATE SET tg_username = EXCLUDED.tg_username,"
        "    first_name = EXCLUDED.first_name, language_code = EXCLUDED.language_code, updated_at = now()"
        "  RETURNING *, (xmax = 0) AS created"
        "), ev AS ("
        "  INSERT INTO analytics_events (user_id, kind, local_date)"
        "  SELECT id, 'first_contact', (now() AT TIME ZONE coalesce(timezone, 'UTC'))::date FROM u WHERE created"
        ") SELECT ") + kUserColumns + ", created FROM u";
    const auto rows = co_await db_->execSqlCoro(sql, profile.tg_id, profile.username, profile.first_name,
                                                profile.language_code);
    co_return StartResult{toUser(rows[0]), rows[0]["created"].as<bool>()};
}

drogon::Task<std::optional<domain::User>> UsersRepository::findByTgId(std::int64_t tg_id) {
    const std::string sql = std::string("SELECT ") + kUserColumns + " FROM users WHERE tg_id = $1";
    const auto rows = co_await db_->execSqlCoro(sql, tg_id);
    if (rows.empty()) co_return std::nullopt;
    co_return toUser(rows[0]);
}

drogon::Task<std::optional<domain::User>> UsersRepository::setTimezone(std::int64_t tg_id, std::string timezone) {
    const std::string sql = std::string("UPDATE users SET timezone = $2, updated_at = now() WHERE tg_id = $1 RETURNING ") +
                            kUserColumns;
    const auto rows = co_await db_->execSqlCoro(sql, tg_id, timezone);
    if (rows.empty()) co_return std::nullopt;
    co_return toUser(rows[0]);
}

drogon::Task<bool> UsersRepository::timezoneExists(std::string timezone) {
    const std::string sql = "SELECT EXISTS (SELECT 1 FROM pg_timezone_names WHERE name = $1) AS known";
    const auto rows = co_await db_->execSqlCoro(sql, timezone);
    co_return rows[0]["known"].as<bool>();
}

drogon::Task<UsersRepository::LocalClock> UsersRepository::localClock(std::string timezone) {
    const std::string sql =
        "SELECT to_char(now() AT TIME ZONE $1, 'YYYY-MM-DD') AS date, to_char(now() AT TIME ZONE $1, 'HH24:MI') AS time";
    const auto rows = co_await db_->execSqlCoro(sql, timezone);
    co_return LocalClock{rows[0]["date"].as<std::string>(), rows[0]["time"].as<std::string>()};
}

}  // namespace vdaily::repositories
