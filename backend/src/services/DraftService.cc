#include "services/DraftService.h"

#include <algorithm>

#include "domain/EntryFields.h"
#include "repositories/AnalyticsRepository.h"
#include "repositories/Commit.h"
#include "repositories/DraftsRepository.h"
#include "repositories/EntriesRepository.h"
#include "repositories/UsersRepository.h"

namespace vdaily::services {

namespace {

using domain::DraftStatus;
using repositories::AnalyticsRepository;
using repositories::DraftsRepository;
using repositories::EntriesRepository;

// Current fields of an item with a patch applied, cut to the target category.
Json::Value mergeFields(const domain::DraftItem& item, domain::Category target, const std::optional<Json::Value>& patch) {
    Json::Value merged = item.fields;
    if (patch) {
        for (const auto& key : patch->getMemberNames()) {
            if ((*patch)[key].isNull()) {
                merged.removeMember(key);
            } else {
                merged[key] = (*patch)[key];
            }
        }
    }
    if (target == item.category) return merged;

    Json::Value kept(Json::objectValue);
    const auto& known = domain::knownFields(target);
    for (const auto& key : merged.getMemberNames()) {
        if (std::find(known.begin(), known.end(), key) != known.end()) kept[key] = merged[key];
    }
    // "Оплатить интернет" stays the text when a task becomes a note.
    const char* from = domain::mainTextField(item.category);
    const char* to = domain::mainTextField(target);
    if (!kept.isMember(to) && merged.isMember(from) && merged[from].isString()) kept[to] = merged[from];
    // Dated categories share "date"; a task's due date and a note's related date map onto it.
    if (!kept.isMember("date") && domain::requiresDate(target)) {
        const std::string date = domain::entryDate(item.category, merged);
        if (!date.empty()) kept["date"] = date;
    }
    return kept;
}

// What confirm saves: the draft's items with checked fields, or why it may not.
struct ReadyItems {
    DraftService::Error error{DraftService::Error::None};
    std::vector<domain::DraftItem> items;
    std::vector<std::string> details;
};

ReadyItems readyToSave(const domain::Draft& draft, const std::optional<domain::User>& user) {
    using Error = DraftService::Error;
    // «Сохранить как есть» after «Исправить»: the entries were complete when proposed.
    const bool correcting = draft.status == DraftStatus::Clarifying &&
                            draft.question["field"].asString() == domain::kCorrectionField;
    if ((draft.status != DraftStatus::Proposed && !correcting) || draft.items.empty()) {
        return {Error::NotEditable, {}, {}};
    }
    if (draft.expired) return {Error::Expired, {}, {}};
    ReadyItems ready;
    for (const auto& item : draft.items) {
        auto check = domain::checkFields(item.category, item.fields);
        if (!check.ok()) return {Error::InvalidFields, {}, check.errors};
        if (!check.missing.empty()) return {Error::Incomplete, {}, check.missing};
        if (item.category == domain::Category::Calendar && !(user && user->timezone)) {
            return {Error::TimezoneRequired, {}, {}};
        }
        domain::DraftItem saved = item;
        saved.fields = std::move(check.fields);
        ready.items.push_back(std::move(saved));
    }
    return ready;
}

}  // namespace

drogon::Task<DraftService::DraftResult> DraftService::get(std::string draft_id, std::int64_t tg_id) {
    DraftsRepository drafts{db_};
    auto draft = co_await drafts.find(draft_id, tg_id);
    if (!draft) co_return DraftResult{Error::NotFound, {}, {}};
    co_return DraftResult{Error::None, std::move(draft), {}};
}

drogon::Task<DraftService::DraftResult> DraftService::patchItem(std::string draft_id, std::string item_id,
                                                                std::int64_t tg_id,
                                                                std::optional<domain::Category> category,
                                                                std::optional<Json::Value> fields) {
    auto trans = co_await db_->newTransactionCoro();
    std::shared_ptr<drogon::orm::DbClient> client = trans;
    std::optional<DraftResult> result;
    try {
        auto r = co_await patchItemIn(client, std::move(draft_id), std::move(item_id), tg_id, category, std::move(fields));
        result = std::move(r);
    } catch (...) {
        trans->rollback();
        throw;
    }
    client.reset();
    if (result->error != Error::None) {
        trans->rollback();
        co_return std::move(*result);
    }
    co_await repositories::commit(std::move(trans));
    co_return std::move(*result);
}

drogon::Task<DraftService::DraftResult> DraftService::patchItemIn(std::shared_ptr<drogon::orm::DbClient> trans,
                                                                  std::string draft_id, std::string item_id,
                                                                  std::int64_t tg_id,
                                                                  std::optional<domain::Category> category,
                                                                  std::optional<Json::Value> fields) {
    DraftsRepository drafts{trans};
    auto draft = co_await drafts.find(draft_id, tg_id, /*lock=*/true);
    if (!draft) co_return DraftResult{Error::NotFound, {}, {}};
    if (draft->status != DraftStatus::Proposed) co_return DraftResult{Error::NotEditable, {}, {}};
    if (draft->expired) co_return DraftResult{Error::Expired, {}, {}};

    const domain::DraftItem* item = nullptr;
    for (const auto& it : draft->items) {
        if (it.id == item_id) item = &it;
    }
    if (item == nullptr) co_return DraftResult{Error::ItemNotFound, {}, {}};

    const domain::Category target = category.value_or(item->category);
    const Json::Value merged = mergeFields(*item, target, fields);
    auto check = domain::checkFields(target, merged);
    if (!check.ok()) co_return DraftResult{Error::InvalidFields, {}, check.errors};
    if (check.fields.isMember("category")) {
        const std::string code = check.fields["category"].asString();
        const bool known = co_await drafts.expenseCategoryExists(code);
        if (!known) co_return DraftResult{Error::InvalidFields, {}, {"category: unknown expense category"}};
    }

    co_await drafts.updateItem(draft->user_id, draft->id, item->id, target, check.fields, check.missing);
    AnalyticsRepository analytics{trans};
    co_await analytics.recordItems(draft->user_id, draft->id, AnalyticsRepository::ItemEvent::Edited);
    auto updated = co_await drafts.find(draft_id, tg_id);
    co_return DraftResult{Error::None, std::move(updated), {}};
}

drogon::Task<DraftService::DraftResult> DraftService::correct(std::string draft_id, std::int64_t tg_id) {
    DraftsRepository drafts{db_};
    auto draft = co_await drafts.find(draft_id, tg_id);
    if (!draft) co_return DraftResult{Error::NotFound, {}, {}};
    if (draft->expired) co_return DraftResult{Error::Expired, {}, {}};
    if (draft->status == DraftStatus::Clarifying) co_return DraftResult{Error::None, std::move(draft), {}};
    if (draft->status != DraftStatus::Proposed) co_return DraftResult{Error::NotEditable, {}, {}};
    const bool moved = co_await drafts.markCorrecting(draft->user_id, draft->id);
    if (!moved) co_return DraftResult{Error::NotEditable, {}, {}};
    auto updated = co_await drafts.find(draft_id, tg_id);
    co_return DraftResult{Error::None, std::move(updated), {}};
}

drogon::Task<void> DraftService::recordConfirmed(std::string draft_id, std::int64_t tg_id) {
    DraftsRepository drafts{db_};
    repositories::UsersRepository users{db_};
    const auto draft = co_await drafts.find(draft_id, tg_id);
    if (!draft) co_return;
    const auto user = co_await users.findByTgId(tg_id);
    if (readyToSave(*draft, user).error != Error::None) co_return;
    AnalyticsRepository analytics{db_};
    co_await analytics.recordItems(draft->user_id, draft->id, AnalyticsRepository::ItemEvent::Confirmed);
}

drogon::Task<DraftService::ConfirmResult> DraftService::confirm(std::string draft_id, std::int64_t tg_id) {
    co_await recordConfirmed(draft_id, tg_id);
    auto trans = co_await db_->newTransactionCoro();
    std::shared_ptr<drogon::orm::DbClient> client = trans;
    std::optional<ConfirmResult> result;
    try {
        auto r = co_await confirmIn(client, std::move(draft_id), tg_id);
        result = std::move(r);
    } catch (...) {
        trans->rollback();
        throw;
    }
    client.reset();
    if (result->error != Error::None) {
        trans->rollback();
        co_return std::move(*result);
    }
    // NFR-05: "saved" goes back to the bot only once the entries are committed.
    co_await repositories::commit(std::move(trans));
    co_return std::move(*result);
}

drogon::Task<DraftService::ConfirmResult> DraftService::confirmIn(std::shared_ptr<drogon::orm::DbClient> trans,
                                                                  std::string draft_id, std::int64_t tg_id) {
    DraftsRepository drafts{trans};
    EntriesRepository entries{trans};
    repositories::UsersRepository users{trans};
    // The row lock makes a concurrent second confirm wait and then see 'saved'.
    const auto draft = co_await drafts.find(draft_id, tg_id, /*lock=*/true);
    if (!draft) co_return ConfirmResult{Error::NotFound, {}, {}};
    if (draft->status == DraftStatus::Saved) {
        auto ids = co_await entries.savedEntryIds(draft->user_id, draft->id);
        co_return ConfirmResult{Error::None, std::move(ids), {}};
    }
    const auto user = co_await users.findByTgId(tg_id);
    auto ready = readyToSave(*draft, user);
    if (ready.error != Error::None) co_return ConfirmResult{ready.error, {}, std::move(ready.details)};

    std::vector<std::string> ids;
    for (auto& item : ready.items) {
        const std::optional<std::string> zone = user ? user->timezone : std::nullopt;
        auto id = co_await entries.insertFromItem(draft->user_id, std::move(item), zone);
        ids.push_back(std::move(id));
    }
    const bool moved = co_await drafts.markSaved(draft->user_id, draft->id);
    if (!moved) co_return ConfirmResult{Error::NotEditable, {}, {}};
    AnalyticsRepository analytics{trans};
    co_await analytics.recordItems(draft->user_id, draft->id, AnalyticsRepository::ItemEvent::Saved);
    co_return ConfirmResult{Error::None, std::move(ids), {}};
}

drogon::Task<DraftService::DraftResult> DraftService::cancel(std::string draft_id, std::int64_t tg_id) {
    DraftsRepository drafts{db_};
    auto draft = co_await drafts.find(draft_id, tg_id);
    if (!draft) co_return DraftResult{Error::NotFound, {}, {}};
    if (draft->status == DraftStatus::Cancelled) co_return DraftResult{Error::None, std::move(draft), {}};
    const bool cancelled = co_await drafts.markCancelled(draft->user_id, draft->id);
    if (!cancelled) co_return DraftResult{Error::NotEditable, {}, {}};
    AnalyticsRepository analytics{db_};
    co_await analytics.recordItems(draft->user_id, draft->id, AnalyticsRepository::ItemEvent::Cancelled);
    auto updated = co_await drafts.find(draft_id, tg_id);
    co_return DraftResult{Error::None, std::move(updated), {}};
}

drogon::Task<std::size_t> DraftService::purgeExpired() {
    DraftsRepository drafts{db_};
    co_return co_await drafts.purgeExpired();
}

}  // namespace vdaily::services
