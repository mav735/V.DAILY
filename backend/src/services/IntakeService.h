#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "clients/EntryExtractor.h"
#include "clients/SpeechToText.h"
#include "domain/Draft.h"

namespace vdaily::services {

// A message becomes a draft of proposed entries (FR-02..FR-06, FR-10):
//
//   voice -> speech recognition -> 1000-character limit -+
//   text (limit checked by the controller) --------------+-> extraction -> draft
//
// The draft is written only after extraction, with all its items at once:
// 'proposed' when every item is complete, 'clarifying' with one question
// when an item misses a required field or the model asks something. No
// entry exists until confirm (FR-08). A failed step leaves no draft with the
// text in it (FR-26): recognition errors leave nothing, extraction errors a
// 'failed' draft that records only the failure.
class IntakeService {
   public:
    enum class Error {
        None,
        NotRecognized,      // no speech, or not decodable audio
        VoiceTooLong,       // over the recognizer's duration limit
        TranscriptTooLong,  // FR-27
        SttFailed,          // recognizer unavailable: try again later
        NothingFound,       // no entry in the message ("Привет"): no draft
        ExtractionFailed,   // language model unavailable or unusable
    };
    struct Result {
        Error error{Error::None};
        std::optional<domain::Draft> draft;
        std::string transcript;  // what was heard, for voice errors after recognition
    };

    // Users without a timezone get dates in this zone; confirming a calendar
    // entry still asks for theirs (FR-25, TIMEZONE_REQUIRED).
    static constexpr const char* kFallbackTimezone = "Europe/Moscow";

    IntakeService(std::shared_ptr<drogon::orm::DbClient> db, clients::SpeechToText& stt,
                  clients::EntryExtractor& extractor)
        : db_(std::move(db)), stt_(stt), extractor_(extractor) {}

    // `user_id` is users.id of `tg_id`, already checked by the caller; so is
    // the length of `text`.
    drogon::Task<Result> fromText(std::string user_id, std::int64_t tg_id, std::string text);
    drogon::Task<Result> fromVoice(std::string user_id, std::int64_t tg_id, std::string audio);

   private:
    drogon::Task<Result> propose(std::string user_id, std::int64_t tg_id, std::string source, std::string text,
                                 std::optional<int> voice_duration_sec);

    std::shared_ptr<drogon::orm::DbClient> db_;
    clients::SpeechToText& stt_;
    clients::EntryExtractor& extractor_;
};

}  // namespace vdaily::services
