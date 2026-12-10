#include "repositories/DraftsRepository.h"

#include <stdexcept>

namespace vdaily::repositories {

namespace {

Json::Value parseJson(const std::string& text) {
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    if (!reader->parse(text.data(), text.data() + text.size(), &root, &errs)) {
        throw std::runtime_error("invalid JSON in the database: " + errs);
    }
    return root;
}

std::string toJsonText(const Json::Value& value) {
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    return Json::writeString(builder, value);
}

// '{a,b}' for a TEXT[] parameter. Field names are plain identifiers.
std::string toPgArray(const std::vector<std::string>& items) {
    std::string out = "{";
    for (std::size_t i = 0; i < items.size(); ++i) out += (i ? "," : "") + items[i];
    return out + "}";
}

}  // namespace

drogon::Task<std::optional<domain::Draft>> DraftsRepository::find(std::string draft_id, std::int64_t tg_id,
                                                                  bool lock) {
    std::string sql =
        "SELECT d.id::text, d.user_id::text, d.status, d.source, d.input_text, d.question::text AS question, "
        "  d.expires_at < now() AS expired "
        "FROM drafts d JOIN users u ON u.id = d.user_id "
        "WHERE d.id = $1::uuid AND u.tg_id = $2";
    if (lock) sql += " FOR UPDATE OF d";
    const auto rows = co_await db_->execSqlCoro(sql, draft_id, tg_id);
    if (rows.empty()) co_return std::nullopt;

    const auto& r = rows[0];
    domain::Draft d;
    d.id = r["id"].as<std::string>();
    d.user_id = r["user_id"].as<std::string>();
    d.status = domain::parseDraftStatus(r["status"].as<std::string>()).value_or(domain::DraftStatus::Failed);
    d.source = r["source"].as<std::string>();
    if (!r["input_text"].isNull()) d.input_text = r["input_text"].as<std::string>();
    d.question = r["question"].isNull() ? Json::Value(Json::nullValue) : parseJson(r["question"].as<std::string>());
    d.expired = r["expired"].as<bool>();

    const std::string items_sql =
        "SELECT id::text, position, category, fields::text AS fields, array_to_json(missing)::text AS missing, edited "
        "FROM draft_items WHERE draft_id = $1::uuid ORDER BY position";
    const auto items = co_await db_->execSqlCoro(items_sql, draft_id);
    for (const auto& row : items) {
        domain::DraftItem item;
        item.id = row["id"].as<std::string>();
        item.position = row["position"].as<int>();
        item.category = domain::parseCategory(row["category"].as<std::string>()).value_or(domain::Category::Journal);
        item.fields = parseJson(row["fields"].as<std::string>());
        for (const auto& m : parseJson(row["missing"].as<std::string>())) item.missing.push_back(m.asString());
        item.edited = row["edited"].as<bool>();
        d.items.push_back(std::move(item));
    }
    co_return d;
}

drogon::Task<std::string> DraftsRepository::createProposed(std::string user_id, std::string source,
                                                         std::string input_text,
                                                         std::optional<int> voice_duration_sec,
                                                         std::vector<domain::ProposedItem> items,
                                                         std::optional<domain::ClarifyingQuestion> question) {
    const std::string status = question ? "clarifying" : "proposed";
    const std::string draft_sql =
        "INSERT INTO drafts (user_id, source, status, input_text, voice_duration_sec) "
        "VALUES ($1::uuid, $2, $3, $4, NULLIF($5, '')::integer) RETURNING id::text AS id";
    const std::string duration = voice_duration_sec ? std::to_string(*voice_duration_sec) : std::string();
    const auto rows = co_await db_->execSqlCoro(draft_sql, user_id, source, status, input_text, duration);
    const std::string draft_id = rows[0]["id"].as<std::string>();

    // The proposal is stored twice: proposed_* stays as it was (M-03), the
    // other pair takes the user's edits.
    const std::string item_sql =
        "INSERT INTO draft_items (draft_id, position, proposed_category, proposed_fields, category, fields, missing) "
        "VALUES ($1::uuid, $2::smallint, $3, $4::jsonb, $3, $4::jsonb, $5::text[]) RETURNING id::text AS id";
    std::vector<std::string> item_ids;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const std::string position = std::to_string(i);
        const std::string code(domain::toCode(items[i].category));
        const std::string fields = toJsonText(items[i].fields);
        const std::string missing = toPgArray(items[i].missing);
        const auto item_rows = co_await db_->execSqlCoro(item_sql, draft_id, position, code, fields, missing);
        item_ids.push_back(item_rows[0]["id"].as<std::string>());
    }

    if (question) {
        Json::Value q;
        q["item_id"] = item_ids.at(question->index);
        q["field"] = question->field;
        q["text"] = question->text.empty() ? Json::Value(Json::nullValue) : Json::Value(question->text);
        const std::string question_sql = "UPDATE drafts SET question = $2::jsonb WHERE id = $1::uuid";
        const std::string question_text = toJsonText(q);
        co_await db_->execSqlCoro(question_sql, draft_id, question_text);
    }
    co_return draft_id;
}

drogon::Task<void> DraftsRepository::createFailed(std::string user_id, std::string source,
                                                  std::optional<int> voice_duration_sec, std::string failure_code) {
    const std::string sql =
        "INSERT INTO drafts (user_id, source, status, voice_duration_sec, failure_code) "
        "VALUES ($1::uuid, $2, 'failed', NULLIF($3, '')::integer, $4)";
    const std::string duration = voice_duration_sec ? std::to_string(*voice_duration_sec) : std::string();
    co_await db_->execSqlCoro(sql, user_id, source, duration, failure_code);
}

drogon::Task<void> DraftsRepository::updateItem(std::string user_id, std::string draft_id, std::string item_id,
                                                domain::Category category, Json::Value fields,
                                                std::vector<std::string> missing) {
    const std::string sql =
        "UPDATE draft_items i SET category = $4, fields = $5::jsonb, missing = $6::text[] "
        "FROM drafts d WHERE i.id = $3::uuid AND i.draft_id = d.id AND d.id = $2::uuid AND d.user_id = $1::uuid";
    const std::string code(domain::toCode(category));
    const std::string fields_text = toJsonText(fields);
    const std::string missing_text = toPgArray(missing);
    co_await db_->execSqlCoro(sql, user_id, draft_id, item_id, code, fields_text, missing_text);
    const std::string touch = "UPDATE drafts SET updated_at = now() WHERE id = $2::uuid AND user_id = $1::uuid";
    co_await db_->execSqlCoro(touch, user_id, draft_id);
}

drogon::Task<bool> DraftsRepository::markSaved(std::string user_id, std::string draft_id) {
    const std::string sql =
        "UPDATE drafts SET status = 'saved', decided_at = now(), updated_at = now() "
        "WHERE id = $2::uuid AND user_id = $1::uuid AND status = 'proposed'";
    const auto result = co_await db_->execSqlCoro(sql, user_id, draft_id);
    co_return result.affectedRows() == 1;
}

drogon::Task<bool> DraftsRepository::markCancelled(std::string user_id, std::string draft_id) {
    const std::string sql =
        "UPDATE drafts SET status = 'cancelled', decided_at = now(), updated_at = now(), question = NULL "
        "WHERE id = $2::uuid AND user_id = $1::uuid AND status IN ('proposed', 'clarifying')";
    const auto result = co_await db_->execSqlCoro(sql, user_id, draft_id);
    co_return result.affectedRows() == 1;
}

drogon::Task<bool> DraftsRepository::expenseCategoryExists(std::string code) {
    const std::string sql = "SELECT EXISTS (SELECT 1 FROM expense_categories WHERE code = $1) AS known";
    const auto rows = co_await db_->execSqlCoro(sql, code);
    co_return rows[0]["known"].as<bool>();
}

drogon::Task<std::vector<domain::ExpenseCategory>> DraftsRepository::expenseCategories() {
    const std::string sql = "SELECT code, title FROM expense_categories ORDER BY position";
    const auto rows = co_await db_->execSqlCoro(sql);
    std::vector<domain::ExpenseCategory> out;
    for (const auto& r : rows) out.push_back({r["code"].as<std::string>(), r["title"].as<std::string>()});
    co_return out;
}

drogon::Task<std::size_t> DraftsRepository::purgeExpired() {
    const std::string sql =
        "DELETE FROM drafts WHERE expires_at < now() - interval '1 hour' "
        "AND status IN ('received', 'proposed', 'clarifying')";
    const auto result = co_await db_->execSqlCoro(sql);
    co_return result.affectedRows();
}

}  // namespace vdaily::repositories
