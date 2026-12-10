#include "repositories/EntriesRepository.h"

#include "domain/EntryFields.h"

namespace vdaily::repositories {

namespace {

std::string toJsonText(const Json::Value& value) {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString(builder, value);
}

// Shared head of every insert: the entries row. $1 user, $2 category,
// $3 draft item, $4 entry date or '', $5 fields (jsonb).
constexpr const char* kInsertEntry =
    "WITH e AS ("
    "  INSERT INTO entries (user_id, category, draft_item_id, entry_date)"
    "  VALUES ($1::uuid, $2, $3::uuid, NULLIF($4::text, '')::date) RETURNING id"
    "), f AS (SELECT $5::jsonb AS j) ";

// $6 is the zone the date and time were said in (FR-13, FR-25).
constexpr const char* kInsertCalendar =
    ", c AS ("
    "  INSERT INTO calendar_events (entry_id, title, event_time, timezone, description)"
    "  SELECT e.id, f.j->>'title', (f.j->>'time')::time, $6, f.j->>'description' FROM e, f"
    "  RETURNING entry_id, event_time"
    "), r AS ("
    "  INSERT INTO reminders (entry_id, remind_at)"
    "  SELECT c.entry_id,"
    "         ((NULLIF($4::text, '')::date + c.event_time) AT TIME ZONE $6) - make_interval(mins => (f.j->>'remind_before_minutes')::int)"
    "  FROM c, f WHERE c.event_time IS NOT NULL AND f.j->>'remind_before_minutes' IS NOT NULL"
    ") SELECT id::text FROM e";

constexpr const char* kInsertFinance =
    ", x AS ("
    "  INSERT INTO expenses (entry_id, amount_minor, currency, expense_category, description)"
    "  SELECT e.id, (f.j->>'amount_minor')::bigint, 'RUB', f.j->>'category', f.j->>'description' FROM e, f"
    ") SELECT id::text FROM e";

constexpr const char* kInsertFood =
    ", m AS ("
    "  INSERT INTO meals (entry_id, description, meal_type, quantity, kcal, protein_g, fat_g, carbs_g, portion_assumed)"
    "  SELECT e.id, f.j->>'description', f.j->>'meal_type', f.j->>'quantity', (f.j->>'kcal')::numeric,"
    "         (f.j->>'protein_g')::numeric, (f.j->>'fat_g')::numeric, (f.j->>'carbs_g')::numeric,"
    "         coalesce((f.j->>'portion_assumed')::boolean, false) FROM e, f"
    ") SELECT id::text FROM e";

constexpr const char* kInsertTask =
    ", t AS ("
    "  INSERT INTO tasks (entry_id, text, due_time) SELECT e.id, f.j->>'text', (f.j->>'due_time')::time FROM e, f"
    ") SELECT id::text FROM e";

constexpr const char* kInsertJournal =
    ", n AS (INSERT INTO journal_notes (entry_id, text) SELECT e.id, f.j->>'text' FROM e, f)"
    " SELECT id::text FROM e";

Json::Value text(const drogon::orm::Row& row, const char* column) {
    return row[column].isNull() ? Json::Value(Json::nullValue) : Json::Value(row[column].as<std::string>());
}

Json::Value number(const drogon::orm::Row& row, const char* column) {
    return row[column].isNull() ? Json::Value(Json::nullValue) : Json::Value(row[column].as<double>());
}

Json::Value integer(const drogon::orm::Row& row, const char* column) {
    return row[column].isNull() ? Json::Value(Json::nullValue) : Json::Value(Json::Int64(row[column].as<std::int64_t>()));
}

}  // namespace

drogon::Task<std::string> EntriesRepository::insertFromItem(std::string user_id, domain::DraftItem item,
                                                            std::optional<std::string> timezone) {
    const std::string code(domain::toCode(item.category));
    const std::string date = domain::entryDate(item.category, item.fields);
    const std::string fields = toJsonText(item.fields);
    std::string sql = kInsertEntry;
    switch (item.category) {
        case domain::Category::Calendar: {
            sql += kInsertCalendar;
            const std::string zone = timezone.value_or("");
            const auto rows = co_await db_->execSqlCoro(sql, user_id, code, item.id, date, fields, zone);
            co_return rows[0]["id"].as<std::string>();
        }
        case domain::Category::Finance: sql += kInsertFinance; break;
        case domain::Category::Food: sql += kInsertFood; break;
        case domain::Category::Task: sql += kInsertTask; break;
        case domain::Category::Journal: sql += kInsertJournal; break;
    }
    const auto rows = co_await db_->execSqlCoro(sql, user_id, code, item.id, date, fields);
    co_return rows[0]["id"].as<std::string>();
}

drogon::Task<std::vector<std::string>> EntriesRepository::savedEntryIds(std::string user_id, std::string draft_id) {
    const std::string sql =
        "SELECT e.id::text FROM entries e JOIN draft_items i ON i.id = e.draft_item_id "
        "WHERE i.draft_id = $2::uuid AND e.user_id = $1::uuid ORDER BY i.position";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, draft_id);
    std::vector<std::string> ids;
    for (const auto& row : rows) ids.push_back(row["id"].as<std::string>());
    co_return ids;
}

drogon::Task<std::string> EntriesRepository::resolveDay(std::string user_id, std::optional<std::string> date) {
    // Without a chosen zone "today" is the UTC date (FR-25 asks for the zone in the bot).
    const std::string sql =
        "SELECT coalesce($2::date, (now() AT TIME ZONE coalesce(timezone, 'UTC'))::date)::text AS day "
        "FROM users WHERE id = $1::uuid";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, date);
    co_return rows[0]["day"].as<std::string>();
}

drogon::Task<Json::Value> EntriesRepository::events(std::string user_id, std::string from, std::string to) {
    const std::string sql =
        "SELECT e.id::text, c.title, e.entry_date::text AS date, to_char(c.event_time, 'HH24:MI') AS time,"
        "  c.description,"
        "  (SELECT round(extract(epoch FROM ((e.entry_date + c.event_time) AT TIME ZONE c.timezone) - r.remind_at) / 60)::bigint"
        "     FROM reminders r WHERE r.entry_id = e.id ORDER BY r.remind_at LIMIT 1) AS remind_before_minutes "
        "FROM entries e JOIN calendar_events c ON c.entry_id = e.id "
        "WHERE e.user_id = $1::uuid AND e.entry_date BETWEEN $2::date AND $3::date "
        "ORDER BY e.entry_date, c.event_time NULLS FIRST, e.created_at";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, from, to);
    Json::Value out(Json::arrayValue);
    for (const auto& r : rows) {
        Json::Value v;
        v["id"] = r["id"].as<std::string>();
        v["title"] = r["title"].as<std::string>();
        v["date"] = r["date"].as<std::string>();
        v["time"] = text(r, "time");
        v["description"] = text(r, "description");
        v["remind_before_minutes"] = integer(r, "remind_before_minutes");
        out.append(v);
    }
    co_return out;
}

drogon::Task<Json::Value> EntriesRepository::tasksDue(std::string user_id, std::string day) {
    const std::string sql =
        "SELECT e.id::text, t.text, e.entry_date::text AS due_date, to_char(t.due_time, 'HH24:MI') AS due_time,"
        "  t.done_at IS NOT NULL AS done "
        "FROM entries e JOIN tasks t ON t.entry_id = e.id "
        "WHERE e.user_id = $1::uuid AND e.entry_date = $2::date "
        "ORDER BY t.due_time NULLS LAST, e.created_at";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, day);
    Json::Value out(Json::arrayValue);
    for (const auto& r : rows) {
        Json::Value v;
        v["id"] = r["id"].as<std::string>();
        v["text"] = r["text"].as<std::string>();
        v["due_date"] = r["due_date"].as<std::string>();
        v["due_time"] = text(r, "due_time");
        v["done"] = r["done"].as<bool>();
        out.append(v);
    }
    co_return out;
}

drogon::Task<Json::Value> EntriesRepository::expenses(std::string user_id, std::string from, std::string to) {
    const std::string sql =
        "SELECT e.id::text, x.amount_minor, x.currency, x.expense_category AS category, x.description,"
        "  e.entry_date::text AS date "
        "FROM entries e JOIN expenses x ON x.entry_id = e.id "
        "WHERE e.user_id = $1::uuid AND e.entry_date BETWEEN $2::date AND $3::date "
        "ORDER BY e.entry_date DESC, e.created_at DESC";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, from, to);
    Json::Value out(Json::arrayValue);
    for (const auto& r : rows) {
        Json::Value v;
        v["id"] = r["id"].as<std::string>();
        v["amount_minor"] = Json::Int64(r["amount_minor"].as<std::int64_t>());
        v["currency"] = r["currency"].as<std::string>();
        v["category"] = r["category"].as<std::string>();
        v["description"] = text(r, "description");
        v["date"] = r["date"].as<std::string>();
        out.append(v);
    }
    co_return out;
}

drogon::Task<Json::Value> EntriesRepository::expenseTotals(std::string user_id, std::string from, std::string to) {
    const std::string sql =
        "SELECT x.expense_category AS category, sum(x.amount_minor)::bigint AS amount_minor "
        "FROM entries e JOIN expenses x ON x.entry_id = e.id "
        "WHERE e.user_id = $1::uuid AND e.entry_date BETWEEN $2::date AND $3::date "
        "GROUP BY 1 ORDER BY 2 DESC, 1";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, from, to);
    Json::Value out(Json::arrayValue);
    for (const auto& r : rows) {
        Json::Value v;
        v["category"] = r["category"].as<std::string>();
        v["amount_minor"] = Json::Int64(r["amount_minor"].as<std::int64_t>());
        out.append(v);
    }
    co_return out;
}

drogon::Task<Json::Value> EntriesRepository::meals(std::string user_id, std::string day) {
    const std::string sql =
        "SELECT e.id::text, m.description, m.meal_type, m.quantity, m.kcal::float8 AS kcal,"
        "  m.protein_g::float8 AS protein_g, m.fat_g::float8 AS fat_g, m.carbs_g::float8 AS carbs_g,"
        "  m.portion_assumed, e.entry_date::text AS date "
        "FROM entries e JOIN meals m ON m.entry_id = e.id "
        "WHERE e.user_id = $1::uuid AND e.entry_date = $2::date "
        "ORDER BY e.created_at";
    const auto rows = co_await db_->execSqlCoro(sql, user_id, day);
    Json::Value out(Json::arrayValue);
    for (const auto& r : rows) {
        Json::Value v;
        v["id"] = r["id"].as<std::string>();
        v["description"] = r["description"].as<std::string>();
        v["meal_type"] = text(r, "meal_type");
        v["quantity"] = text(r, "quantity");
        v["kcal"] = number(r, "kcal");
        v["protein_g"] = number(r, "protein_g");
        v["fat_g"] = number(r, "fat_g");
        v["carbs_g"] = number(r, "carbs_g");
        v["portion_assumed"] = r["portion_assumed"].as<bool>();
        v["date"] = r["date"].as<std::string>();
        out.append(v);
    }
    co_return out;
}

}  // namespace vdaily::repositories
