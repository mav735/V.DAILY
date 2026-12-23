#include "services/IntakeService.h"

#include <trantor/utils/Logger.h>

#include <cmath>

#include "domain/MessageLimit.h"
#include "repositories/AnalyticsRepository.h"
#include "repositories/Commit.h"
#include "repositories/DraftsRepository.h"
#include "repositories/UsersRepository.h"

namespace vdaily::services {

using clients::Extraction;
using clients::Transcription;
using ItemEvent = repositories::AnalyticsRepository::ItemEvent;

namespace {

std::vector<domain::ProposedItem> proposeAll(const Extraction& extraction, const domain::ExtractionContext& context) {
    std::vector<domain::ProposedItem> items;
    for (const auto& extracted : extraction.items) {
        items.push_back(domain::proposeItem(extracted, context.expense_categories));
    }
    return items;
}

// Why a transcription cannot be processed as a message, or None.
IntakeService::Error transcriptError(const Transcription& heard) {
    using Error = IntakeService::Error;
    switch (heard.status) {
        case Transcription::Status::Ok: break;
        case Transcription::Status::BadAudio: return Error::NotRecognized;
        case Transcription::Status::TooLong: return Error::VoiceTooLong;
        case Transcription::Status::Failed: return Error::SttFailed;
    }
    switch (domain::checkMessage(heard.text)) {
        case domain::MessageCheck::Ok: return Error::None;
        case domain::MessageCheck::Empty: return Error::NotRecognized;
        case domain::MessageCheck::TooLong: return Error::TranscriptTooLong;
        case domain::MessageCheck::InvalidUtf8: LOG_ERROR << "stt: transcript is not UTF-8"; return Error::SttFailed;
    }
    return Error::SttFailed;
}

}  // namespace

drogon::Task<IntakeService::Result> IntakeService::fromText(std::string user_id, std::int64_t tg_id,
                                                            std::string text) {
    std::string source = "text";
    const std::optional<int> no_duration;
    co_return co_await intake(std::move(user_id), tg_id, std::move(source), std::move(text), no_duration);
}

drogon::Task<IntakeService::Result> IntakeService::fromVoice(std::string user_id, std::int64_t tg_id,
                                                             std::string audio) {
    const Transcription heard = co_await stt_.transcribe(std::move(audio));
    std::string source = "voice";
    if (const Error error = transcriptError(heard); error != Error::None) {
        repositories::AnalyticsRepository analytics{db_};
        co_await analytics.recordFailure(std::move(user_id), std::move(source));
        co_return Result{error, {}, {}, false};
    }
    // The measured length, not the one the client claims.
    const std::optional<int> seconds = static_cast<int>(std::lround(heard.duration_sec));
    auto result = co_await intake(std::move(user_id), tg_id, std::move(source), heard.text, seconds);
    result.transcript = heard.text;
    co_return result;
}

drogon::Task<IntakeService::Result> IntakeService::intake(std::string user_id, std::int64_t tg_id,
                                                          std::string source, std::string text,
                                                          std::optional<int> voice_duration_sec) {
    repositories::DraftsRepository drafts{db_};
    const auto open = co_await drafts.openFollowupDraft(user_id, kFollowupWindowMinutes);
    if (open) {
        auto answered = co_await answer(*open, tg_id, text);
        // Closed or full in the meantime: then it is a new message after all.
        const bool superseded = answered.error == Error::NotAwaitingAnswer || answered.error == Error::DraftExpired ||
                                answered.error == Error::DraftNotFound || answered.error == Error::TooManyFollowups;
        if (!superseded) co_return answered;
    }
    co_return co_await propose(std::move(user_id), tg_id, std::move(source), std::move(text), voice_duration_sec);
}

drogon::Task<domain::ExtractionContext> IntakeService::contextFor(std::int64_t tg_id,
                                                                  std::optional<std::string> draft_id) {
    repositories::UsersRepository users{db_};
    repositories::DraftsRepository drafts{db_};
    const auto user = co_await users.findByTgId(tg_id);
    const std::string zone = (user && user->timezone) ? *user->timezone : kFallbackTimezone;
    repositories::UsersRepository::LocalClock clock;
    if (draft_id) {
        clock = co_await drafts.createdClock(*draft_id, zone);
    } else {
        clock = co_await users.localClock(zone);
    }
    auto categories = co_await drafts.expenseCategories();
    co_return domain::ExtractionContext{clock.date, clock.time, zone, std::move(categories)};
}

drogon::Task<IntakeService::Result> IntakeService::propose(std::string user_id, std::int64_t tg_id,
                                                           std::string source, std::string text,
                                                           std::optional<int> voice_duration_sec) {
    repositories::DraftsRepository drafts{db_};
    const std::optional<std::string> now;
    const auto context = co_await contextFor(tg_id, now);

    // No transaction is open while the model thinks.
    std::string turn = domain::userTurn(text, {});
    const Extraction extraction = co_await extractor_.extract(std::move(turn), context);
    if (extraction.status != Extraction::Status::Ok) {
        const std::string code = "EXTRACTION_FAILED";
        co_await drafts.createFailed(user_id, source, voice_duration_sec, code);
        repositories::AnalyticsRepository analytics{db_};
        co_await analytics.recordFailure(std::move(user_id), std::move(source));
        co_return Result{Error::ExtractionFailed, {}, {}, false};
    }
    if (extraction.items.empty()) co_return Result{Error::NothingFound, {}, {}, false};

    auto items = proposeAll(extraction, context);
    const auto question = domain::firstQuestion(items);

    auto trans = co_await db_->newTransactionCoro();
    std::shared_ptr<drogon::orm::DbClient> client = trans;
    std::string draft_id;
    try {
        repositories::DraftsRepository in_trans{client};
        draft_id = co_await in_trans.createProposed(user_id, std::move(source), std::move(text), voice_duration_sec,
                                                     std::move(items), question);
        repositories::AnalyticsRepository analytics{client};
        co_await analytics.recordItems(std::move(user_id), draft_id, ItemEvent::Proposed);
    } catch (...) {
        trans->rollback();
        throw;
    }
    client.reset();
    // The bot shows the draft only after it is committed: a tap on it must find it.
    co_await repositories::commit(std::move(trans));
    auto draft = co_await drafts.find(draft_id, tg_id);
    co_return Result{Error::None, std::move(draft), {}, false};
}

drogon::Task<IntakeService::Result> IntakeService::answer(std::string draft_id, std::int64_t tg_id,
                                                          std::string text) {
    repositories::DraftsRepository drafts{db_};
    const auto draft = co_await drafts.find(draft_id, tg_id);
    if (!draft) co_return Result{Error::DraftNotFound, {}, {}, true};
    if (draft->status != domain::DraftStatus::Clarifying || !draft->input_text) {
        co_return Result{Error::NotAwaitingAnswer, {}, {}, true};
    }
    if (draft->expired) co_return Result{Error::DraftExpired, {}, {}, true};
    if (draft->followups.size() >= kMaxFollowups) co_return Result{Error::TooManyFollowups, {}, {}, true};

    domain::Followup next;
    const bool correction = draft->question["field"].asString() == domain::kCorrectionField;
    next.kind = correction ? domain::Followup::Kind::Correction : domain::Followup::Kind::Answer;
    next.question = domain::questionForModel(draft->question, draft->items);
    next.answer = std::move(text);
    std::vector<domain::Followup> followups = draft->followups;
    followups.push_back(std::move(next));

    const std::optional<std::string> created = draft->id;
    const auto context = co_await contextFor(tg_id, created);
    // No transaction is open while the model thinks; the draft stays as it was if it fails.
    std::string turn = domain::userTurn(*draft->input_text, followups);
    const Extraction extraction = co_await extractor_.extract(std::move(turn), context);
    if (extraction.status != Extraction::Status::Ok) co_return Result{Error::ExtractionFailed, {}, {}, true};

    auto items = proposeAll(extraction, context);
    const auto question = domain::firstQuestion(items);

    auto trans = co_await db_->newTransactionCoro();
    std::shared_ptr<drogon::orm::DbClient> client = trans;
    Error error = Error::None;
    try {
        repositories::DraftsRepository in_trans{client};
        repositories::AnalyticsRepository analytics{client};
        const auto locked = co_await in_trans.find(draft_id, tg_id, /*lock=*/true);
        // Decided, expired or answered by a concurrent message while the model ran.
        if (!locked || locked->status != domain::DraftStatus::Clarifying || locked->expired ||
            locked->followups.size() != draft->followups.size()) {
            error = Error::NotAwaitingAnswer;
        } else if (items.empty()) {
            // "Убери всё": nothing left to save.
            co_await in_trans.markCancelled(draft->user_id, draft->id);
            co_await analytics.recordItems(draft->user_id, draft->id, ItemEvent::Cancelled);
        } else {
            // Entries past the new list are about to be deleted.
            const int kept = static_cast<int>(items.size());
            co_await analytics.recordItems(draft->user_id, draft->id, ItemEvent::Cancelled, kept);
            co_await in_trans.replaceItems(draft->user_id, draft->id, std::move(items), correction, question,
                                           std::move(followups));
            co_await analytics.recordItems(draft->user_id, draft->id, ItemEvent::Proposed);
            co_await analytics.recordItems(draft->user_id, draft->id, ItemEvent::Edited);
        }
    } catch (...) {
        trans->rollback();
        throw;
    }
    client.reset();
    if (error != Error::None) {
        trans->rollback();
        co_return Result{error, {}, {}, true};
    }
    co_await repositories::commit(std::move(trans));
    auto updated = co_await drafts.find(draft_id, tg_id);
    co_return Result{Error::None, std::move(updated), {}, true};
}

}  // namespace vdaily::services
