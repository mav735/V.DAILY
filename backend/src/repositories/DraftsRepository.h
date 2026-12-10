#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "domain/Draft.h"

namespace vdaily::repositories {

// SQL for drafts and draft_items. Every lookup is scoped to the owner's
// Telegram id (NFR-08). Pass a transaction as `db` to group calls.
class DraftsRepository {
   public:
    explicit DraftsRepository(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    // The draft with its items, if it belongs to tg_id. `lock` takes a row
    // lock on the draft until the surrounding transaction ends.
    drogon::Task<std::optional<domain::Draft>> find(std::string draft_id, std::int64_t tg_id, bool lock = false);

    // A new draft in status 'received' for the owner `user_id` (users.id);
    // returns its id. The input already passed the 1000-character limit.
    drogon::Task<std::string> createReceived(std::string user_id, std::string source, std::string input_text,
                                             std::optional<int> voice_duration_sec);

    // Overwrites the current category, fields and missing list of one item.
    // `user_id` is the draft owner (domain::Draft::user_id).
    drogon::Task<void> updateItem(std::string user_id, std::string draft_id, std::string item_id,
                                  domain::Category category, Json::Value fields, std::vector<std::string> missing);

    // proposed -> saved. False when the draft was not proposed any more.
    drogon::Task<bool> markSaved(std::string user_id, std::string draft_id);

    // proposed | clarifying -> cancelled. False when it was neither.
    drogon::Task<bool> markCancelled(std::string user_id, std::string draft_id);

    drogon::Task<bool> expenseCategoryExists(std::string code);

    // Deletes undecided drafts an hour past expires_at, with their items, for
    // all users: the only query here that is not per owner. In that hour a
    // late tap still gets DRAFT_EXPIRED rather than "not found".
    drogon::Task<std::size_t> purgeExpired();

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::repositories
