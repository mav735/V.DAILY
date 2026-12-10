#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "clients/SpeechToText.h"
#include "domain/Draft.h"

namespace vdaily::services {

// FR-03: a voice message becomes a draft. Speech recognition first, then the
// same 1000-character limit as text (FR-27); a draft exists only when both
// pass, so a failed or over-limit message leaves nothing behind (FR-26).
// Until extraction (I05) the draft stays 'received' with its transcript.
class VoiceIntakeService {
   public:
    enum class Error {
        None,
        NotRecognized,      // no speech, or not decodable audio
        VoiceTooLong,       // over the recognizer's duration limit
        TranscriptTooLong,  // FR-27
        SttFailed,          // recognizer unavailable: try again later
    };
    struct Result {
        Error error{Error::None};
        std::optional<domain::Draft> draft;
    };

    VoiceIntakeService(std::shared_ptr<drogon::orm::DbClient> db, clients::SpeechToText& stt)
        : db_(std::move(db)), stt_(stt) {}

    // `user_id` is users.id of `tg_id`, already checked by the caller.
    drogon::Task<Result> createFromVoice(std::string user_id, std::int64_t tg_id, std::string audio);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
    clients::SpeechToText& stt_;
};

}  // namespace vdaily::services
