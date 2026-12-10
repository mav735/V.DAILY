#include "services/IntakeService.h"

#include <trantor/utils/Logger.h>

#include <cmath>

#include "domain/Extraction.h"
#include "domain/MessageLimit.h"
#include "repositories/Commit.h"
#include "repositories/DraftsRepository.h"
#include "repositories/UsersRepository.h"

namespace vdaily::services {

using clients::Extraction;
using clients::Transcription;

drogon::Task<IntakeService::Result> IntakeService::fromText(std::string user_id, std::int64_t tg_id,
                                                            std::string text) {
    std::string source = "text";
    const std::optional<int> no_duration;
    co_return co_await propose(std::move(user_id), tg_id, std::move(source), std::move(text), no_duration);
}

drogon::Task<IntakeService::Result> IntakeService::fromVoice(std::string user_id, std::int64_t tg_id,
                                                             std::string audio) {
    const Transcription heard = co_await stt_.transcribe(std::move(audio));
    switch (heard.status) {
        case Transcription::Status::Ok: break;
        case Transcription::Status::BadAudio: co_return Result{Error::NotRecognized, {}, {}};
        case Transcription::Status::TooLong: co_return Result{Error::VoiceTooLong, {}, {}};
        case Transcription::Status::Failed: co_return Result{Error::SttFailed, {}, {}};
    }
    switch (domain::checkMessage(heard.text)) {
        case domain::MessageCheck::Ok: break;
        case domain::MessageCheck::Empty: co_return Result{Error::NotRecognized, {}, {}};
        case domain::MessageCheck::TooLong: co_return Result{Error::TranscriptTooLong, {}, {}};
        case domain::MessageCheck::InvalidUtf8:
            LOG_ERROR << "stt: transcript is not UTF-8";
            co_return Result{Error::SttFailed, {}, {}};
    }
    // The measured length, not the one the client claims.
    const std::optional<int> seconds = static_cast<int>(std::lround(heard.duration_sec));
    std::string source = "voice";
    auto result = co_await propose(std::move(user_id), tg_id, std::move(source), heard.text, seconds);
    if (result.error != Error::None) result.transcript = heard.text;
    co_return result;
}

drogon::Task<IntakeService::Result> IntakeService::propose(std::string user_id, std::int64_t tg_id,
                                                           std::string source, std::string text,
                                                           std::optional<int> voice_duration_sec) {
    repositories::UsersRepository users{db_};
    repositories::DraftsRepository drafts{db_};
    const auto user = co_await users.findByTgId(tg_id);
    const std::string zone = (user && user->timezone) ? *user->timezone : kFallbackTimezone;
    const auto clock = co_await users.localClock(zone);
    auto categories = co_await drafts.expenseCategories();
    domain::ExtractionContext context{clock.date, clock.time, zone, std::move(categories)};

    // No transaction is open while the model thinks.
    const Extraction extraction = co_await extractor_.extract(text, context);
    if (extraction.status != Extraction::Status::Ok) {
        const std::string code = "EXTRACTION_FAILED";
        co_await drafts.createFailed(user_id, source, voice_duration_sec, code);
        co_return Result{Error::ExtractionFailed, {}, {}};
    }
    if (extraction.items.empty()) co_return Result{Error::NothingFound, {}, {}};

    std::vector<domain::ProposedItem> items;
    for (const auto& extracted : extraction.items) {
        items.push_back(domain::proposeItem(extracted, context.expense_categories));
    }
    const auto question = domain::firstQuestion(items);

    auto trans = co_await db_->newTransactionCoro();
    std::shared_ptr<drogon::orm::DbClient> client = trans;
    std::string draft_id;
    try {
        repositories::DraftsRepository in_trans{client};
        draft_id = co_await in_trans.createProposed(std::move(user_id), std::move(source), std::move(text),
                                                     voice_duration_sec, std::move(items), question);
    } catch (...) {
        trans->rollback();
        throw;
    }
    client.reset();
    // The bot shows the draft only after it is committed: a tap on it must find it.
    co_await repositories::commit(std::move(trans));
    auto draft = co_await drafts.find(draft_id, tg_id);
    co_return Result{Error::None, std::move(draft), {}};
}

}  // namespace vdaily::services
