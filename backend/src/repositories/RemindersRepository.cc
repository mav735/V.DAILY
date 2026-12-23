#include "repositories/RemindersRepository.h"

namespace vdaily::repositories {

namespace {

// Due and not being sent right now: never claimed, or the pause after the
// last attempt is over. It doubles with every attempt, up to an hour, so a
// short outage costs a minute and a user who blocked the bot costs little.
constexpr const char* kReady =
    "r.remind_at <= now() AND (r.status = 'pending' OR (r.status = 'claimed'"
    "  AND r.claimed_at < now() - make_interval(mins => least(60, power(2, r.attempts - 1))::int)))";

}  // namespace

drogon::Task<std::vector<domain::DueReminder>> RemindersRepository::claimDue(int limit) {
    const std::string sql = std::string(
        "WITH ready AS ("
        "  SELECT r.id FROM reminders r WHERE ") + kReady +
        "  ORDER BY r.remind_at LIMIT $1::int FOR UPDATE SKIP LOCKED"
        "), claimed AS ("
        "  UPDATE reminders r SET status = 'claimed', claimed_at = now(), attempts = r.attempts + 1"
        "  FROM ready WHERE r.id = ready.id RETURNING r.id, r.entry_id, r.remind_at"
        ") SELECT r.id::text, u.tg_id, c.title, e.entry_date::text AS event_date,"
        "  to_char(r.remind_at AT TIME ZONE 'UTC', 'YYYY-MM-DD\"T\"HH24:MI:SS\"Z\"') AS remind_at,"
        "  to_char(c.event_time, 'HH24:MI') AS event_time,"
        "  e.entry_date - (now() AT TIME ZONE c.timezone)::date AS days_until "
        "FROM claimed r JOIN calendar_events c ON c.entry_id = r.entry_id "
        "JOIN entries e ON e.id = r.entry_id JOIN users u ON u.id = e.user_id "
        "ORDER BY r.remind_at";
    const auto rows = co_await db_->execSqlCoro(sql, limit);
    std::vector<domain::DueReminder> out;
    for (const auto& row : rows) {
        domain::DueReminder r;
        r.id = row["id"].as<std::string>();
        r.tg_id = row["tg_id"].as<std::int64_t>();
        r.remind_at = row["remind_at"].as<std::string>();
        r.title = row["title"].as<std::string>();
        r.event_date = row["event_date"].as<std::string>();
        r.event_time = row["event_time"].as<std::string>();
        r.days_until = row["days_until"].as<int>();
        out.push_back(std::move(r));
    }
    co_return out;
}

drogon::Task<std::size_t> RemindersRepository::giveUp(int max_attempts, int grace_minutes) {
    const std::string sql = std::string(
        "UPDATE reminders r SET status = 'failed' "
        "FROM calendar_events c JOIN entries e ON e.id = c.entry_id "
        "WHERE c.entry_id = r.entry_id AND ") + kReady +
        " AND (r.attempts >= $1::int"
        "   OR (e.entry_date + c.event_time) AT TIME ZONE c.timezone < now() - make_interval(mins => $2::int))";
    const auto result = co_await db_->execSqlCoro(sql, max_attempts, grace_minutes);
    co_return result.affectedRows();
}

drogon::Task<bool> RemindersRepository::markSent(std::string id) {
    // From any status: a late acknowledgement of a given up reminder is still a delivery.
    const std::string sql =
        "UPDATE reminders SET status = 'sent', sent_at = coalesce(sent_at, now()) WHERE id = $1::uuid";
    const auto result = co_await db_->execSqlCoro(sql, id);
    co_return result.affectedRows() > 0;
}

}  // namespace vdaily::repositories
