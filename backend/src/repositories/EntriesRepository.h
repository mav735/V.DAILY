#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>
#include <json/json.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "domain/Draft.h"

namespace vdaily::repositories {

// SQL for confirmed entries: entries + one detail table per category, and
// reminders. Reads return rows already in the API shape of
// docs/api/openapi.yaml. Every query is scoped to the owner's users.id (NFR-08).
class EntriesRepository {
   public:
    explicit EntriesRepository(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    // Saves one confirmed draft item: the entry, its detail row and, for a
    // calendar event with remind_before_minutes, the reminder (FR-13..FR-19,
    // FR-14). `timezone` is the user's zone; required for calendar items.
    // Run inside the confirm transaction. Returns the new entry id.
    drogon::Task<std::string> insertFromItem(std::string user_id, domain::DraftItem item,
                                             std::optional<std::string> timezone);

    // Entry ids saved from the draft's items, by item position (FR-12).
    drogon::Task<std::vector<std::string>> savedEntryIds(std::string user_id, std::string draft_id);

    // The user's local "today", or `date` itself when given.
    drogon::Task<std::string> resolveDay(std::string user_id, std::optional<std::string> date);

    // CalendarEvent rows in [from, to], by date and time (FR-21, FR-22).
    drogon::Task<Json::Value> events(std::string user_id, std::string from, std::string to);
    // Task rows due on `day` (FR-21).
    drogon::Task<Json::Value> tasksDue(std::string user_id, std::string day);
    // Expense rows in [from, to], newest first (FR-21, FR-23).
    drogon::Task<Json::Value> expenses(std::string user_id, std::string from, std::string to);
    // Per expense category sums in [from, to], largest first (FR-23).
    drogon::Task<Json::Value> expenseTotals(std::string user_id, std::string from, std::string to);
    // Meal rows of `day` (FR-21).
    drogon::Task<Json::Value> meals(std::string user_id, std::string day);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::repositories
