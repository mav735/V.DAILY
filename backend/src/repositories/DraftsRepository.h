#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "domain/Draft.h"
#include "domain/Extraction.h"
#include "repositories/UsersRepository.h"

namespace vdaily::repositories {

// SQL for drafts and draft_items. Every lookup is scoped to the owner's
// Telegram id (NFR-08). Pass a transaction as `db` to group calls.
class DraftsRepository {
   public:
    explicit DraftsRepository(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    // The draft with its items, if it belongs to tg_id. `lock` takes a row
    // lock on the draft until the surrounding transaction ends.
    drogon::Task<std::optional<domain::Draft>> find(std::string draft_id, std::int64_t tg_id, bool lock = false);

    // A new draft of the owner `user_id` (users.id) with its proposed items,
    // in status 'clarifying' when `question` is set and 'proposed' otherwise;
    // returns its id. Several statements: pass a transaction as `db`. The
    // input already passed the 1000-character limit.
    drogon::Task<std::string> createProposed(std::string user_id, std::string source, std::string input_text,
                                             std::optional<int> voice_duration_sec,
                                             std::vector<domain::ProposedItem> items,
                                             std::optional<domain::ClarifyingQuestion> question);

    // A draft in status 'failed' that records the failure, not the text: an
    // undecided message is not kept (docs/data-model.md), and the user is
    // asked to send it again (FR-26).
    drogon::Task<void> createFailed(std::string user_id, std::string source, std::optional<int> voice_duration_sec,
                                    std::string failure_code);

    // Overwrites the current category, fields and missing list of one item.
    // `user_id` is the draft owner (domain::Draft::user_id).
    drogon::Task<void> updateItem(std::string user_id, std::string draft_id, std::string item_id,
                                  domain::Category category, Json::Value fields, std::vector<std::string> missing);

    // The result of a follow-up (FR-07, FR-10) in place of the items, position
    // by position: an item there keeps its id; extra old items go, extra new
    // ones are added. proposed_* takes the new values unless `keep_proposals`
    // (a correction) or the item was edited before, so `edited` keeps telling
    // what the user changed (M-03). Then status ('clarifying' when `question`
    // is set, else 'proposed'), question and followups. Several statements:
    // pass a transaction as `db`.
    drogon::Task<void> replaceItems(std::string user_id, std::string draft_id, std::vector<domain::ProposedItem> items,
                                    bool keep_proposals, std::optional<domain::ClarifyingQuestion> question,
                                    std::vector<domain::Followup> followups);

    // proposed -> clarifying with the correction question («Исправить»).
    // False when the draft was not proposed.
    drogon::Task<bool> markCorrecting(std::string user_id, std::string draft_id);

    // The user's latest draft if it is clarifying, unexpired and was touched
    // in the last `window_minutes`: their next message answers its question
    // rather than starting a new draft. A newer draft of any status, even a
    // failed one, ends that.
    drogon::Task<std::optional<std::string>> openFollowupDraft(std::string user_id, int window_minutes);

    // Local date and time in `timezone` when the draft was created: a
    // follow-up reads "завтра" from the day of the message.
    drogon::Task<UsersRepository::LocalClock> createdClock(std::string draft_id, std::string timezone);

    // proposed, or clarifying after «Исправить» -> saved. False when the
    // draft was neither any more.
    drogon::Task<bool> markSaved(std::string user_id, std::string draft_id);

    // proposed | clarifying -> cancelled. False when it was neither.
    drogon::Task<bool> markCancelled(std::string user_id, std::string draft_id);

    drogon::Task<bool> expenseCategoryExists(std::string code);

    // The expense categories in display order (D-05: a seed list).
    drogon::Task<std::vector<domain::ExpenseCategory>> expenseCategories();

    // Deletes undecided drafts an hour past expires_at, with their items, for
    // all users: the only query here that is not per owner. In that hour a
    // late tap still gets DRAFT_EXPIRED rather than "not found".
    drogon::Task<std::size_t> purgeExpired();

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::repositories
