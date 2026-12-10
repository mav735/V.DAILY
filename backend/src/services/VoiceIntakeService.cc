#include "services/VoiceIntakeService.h"

#include <trantor/utils/Logger.h>

#include <cmath>

#include "domain/MessageLimit.h"
#include "repositories/DraftsRepository.h"

namespace vdaily::services {

using clients::Transcription;

drogon::Task<VoiceIntakeService::Result> VoiceIntakeService::createFromVoice(std::string user_id, std::int64_t tg_id,
                                                                             std::string audio) {
    const Transcription heard = co_await stt_.transcribe(std::move(audio));
    switch (heard.status) {
        case Transcription::Status::Ok: break;
        case Transcription::Status::BadAudio: co_return Result{Error::NotRecognized, {}};
        case Transcription::Status::TooLong: co_return Result{Error::VoiceTooLong, {}};
        case Transcription::Status::Failed: co_return Result{Error::SttFailed, {}};
    }
    switch (domain::checkMessage(heard.text)) {
        case domain::MessageCheck::Ok: break;
        case domain::MessageCheck::Empty: co_return Result{Error::NotRecognized, {}};
        case domain::MessageCheck::TooLong: co_return Result{Error::TranscriptTooLong, {}};
        case domain::MessageCheck::InvalidUtf8:
            LOG_ERROR << "stt: transcript is not UTF-8";
            co_return Result{Error::SttFailed, {}};
    }

    // The measured length, not the one the client claims.
    const std::optional<int> seconds = static_cast<int>(std::lround(heard.duration_sec));
    const std::string source = "voice";
    repositories::DraftsRepository drafts{db_};
    const std::string id = co_await drafts.createReceived(std::move(user_id), source, heard.text, seconds);
    auto draft = co_await drafts.find(id, tg_id);
    co_return Result{Error::None, std::move(draft)};
}

}  // namespace vdaily::services
