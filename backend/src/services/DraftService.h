#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>
#include <json/json.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "domain/Category.h"
#include "domain/Draft.h"

namespace vdaily::services {

// Review of a draft before anything is saved: read, edit one item (FR-07),
// ask for a correction in words (FR-07), confirm (FR-08, FR-11, FR-12),
// cancel (FR-09). Drafts are created, and answers applied, by IntakeService.
//
//   proposed --correct--> clarifying (question "correction") --answer--> proposed | clarifying
//   proposed | clarifying("correction") --confirm--> saved
//   proposed | clarifying --cancel--> cancelled
class DraftService {
   public:
    explicit DraftService(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    enum class Error {
        None,
        NotFound,          // no such draft for this user
        ItemNotFound,      // no such item in the draft
        NotEditable,       // status does not allow the action
        Expired,           // undecided for too long
        Incomplete,        // a required field is still missing (FR-10)
        TimezoneRequired,  // calendar entry but the user has no timezone (FR-25)
        InvalidFields,     // wrong field types or values
    };

    struct DraftResult {
        Error error{Error::None};
        std::optional<domain::Draft> draft;
        std::vector<std::string> details;  // what is wrong, for the error message
    };

    struct ConfirmResult {
        Error error{Error::None};
        std::vector<std::string> entry_ids;  // by item position
        std::vector<std::string> details;
    };

    drogon::Task<DraftResult> get(std::string draft_id, std::int64_t tg_id);

    // Changes the category and/or fields of one item. `fields` is merged into
    // the current ones; a null value removes a field. Moving to another
    // category keeps only the fields that category knows, and the main text.
    drogon::Task<DraftResult> patchItem(std::string draft_id, std::string item_id, std::int64_t tg_id,
                                        std::optional<domain::Category> category, std::optional<Json::Value> fields);

    // «Исправить»: the draft waits for the user's correction in words, which
    // IntakeService applies (FR-07). Already clarifying: returned as it is.
    drogon::Task<DraftResult> correct(std::string draft_id, std::int64_t tg_id);

    // Saves every item in one transaction. Confirming a saved draft again
    // returns the same entry ids and creates nothing (FR-12). Allowed while
    // a correction is awaited: the entries are the ones last shown.
    drogon::Task<ConfirmResult> confirm(std::string draft_id, std::int64_t tg_id);

    // Drops the draft; nothing is saved. Cancelling twice is not an error.
    drogon::Task<DraftResult> cancel(std::string draft_id, std::int64_t tg_id);

    // Background job: deletes undecided drafts whose 24 hours are over, so
    // unconfirmed message text is not kept (docs/data-model.md).
    drogon::Task<std::size_t> purgeExpired();

   private:
    // FR-24: M-04 counts entries the user confirmed that were never saved, so
    // the press is recorded on its own, before the transaction that saves
    // them. Nothing is recorded when confirm is going to refuse.
    drogon::Task<void> recordConfirmed(std::string draft_id, std::int64_t tg_id);

    // The work of patchItem / confirm inside `trans`. They never commit or
    // roll back: the public methods do, after these return and drop `trans`.
    static drogon::Task<DraftResult> patchItemIn(std::shared_ptr<drogon::orm::DbClient> trans, std::string draft_id,
                                                 std::string item_id, std::int64_t tg_id,
                                                 std::optional<domain::Category> category,
                                                 std::optional<Json::Value> fields);
    static drogon::Task<ConfirmResult> confirmIn(std::shared_ptr<drogon::orm::DbClient> trans, std::string draft_id,
                                                 std::int64_t tg_id);

    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::services
