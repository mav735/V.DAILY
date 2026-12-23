#include "repositories/AnalyticsRepository.h"

namespace vdaily::repositories {

namespace {

// The user's local day, for "active days" (M-02); UTC until they pick a zone.
constexpr const char* kLocalDate = "(now() AT TIME ZONE coalesce(u.timezone, 'UTC'))::date";

const char* toKind(AnalyticsRepository::ItemEvent event) {
    using E = AnalyticsRepository::ItemEvent;
    switch (event) {
        case E::Proposed: return "item_proposed";
        case E::Edited: return "item_edited";
        case E::Confirmed: return "item_confirmed";
        case E::Saved: return "item_saved";
        case E::Cancelled: return "item_cancelled";
    }
    return "";
}

}  // namespace

drogon::Task<void> AnalyticsRepository::recordItems(std::string user_id, std::string draft_id, ItemEvent event,
                                                    int from_position) {
    std::string sql = std::string(
        "INSERT INTO analytics_events (user_id, kind, draft_id, draft_item_id, entry_id, category, source, local_date) "
        "SELECT d.user_id, $3, d.id, i.id, e.id, i.category, d.source, ") + kLocalDate +
        " FROM drafts d JOIN users u ON u.id = d.user_id JOIN draft_items i ON i.draft_id = d.id "
        "LEFT JOIN entries e ON e.draft_item_id = i.id "
        "WHERE d.id = $2::uuid AND d.user_id = $1::uuid AND i.position >= $4::int";
    if (event == ItemEvent::Edited) sql += " AND i.edited";
    sql += " ON CONFLICT DO NOTHING";
    const std::string kind = toKind(event);
    co_await db_->execSqlCoro(sql, user_id, draft_id, kind, from_position);
}

drogon::Task<void> AnalyticsRepository::recordFailure(std::string user_id, std::string source) {
    const std::string sql = std::string(
        "INSERT INTO analytics_events (user_id, kind, source, local_date) "
        "SELECT u.id, 'draft_failed', $2, ") + kLocalDate + " FROM users u WHERE u.id = $1::uuid";
    co_await db_->execSqlCoro(sql, user_id, source);
}

}  // namespace vdaily::repositories
