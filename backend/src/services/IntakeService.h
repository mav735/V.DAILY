#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "clients/EntryExtractor.h"
#include "clients/SpeechToText.h"
#include "domain/Draft.h"
#include "domain/Extraction.h"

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
//
// While the user's latest draft waits for an answer (a question, or a
// correction after «Исправить», FR-07), their next message is that answer:
// the model re-reads the message with every follow-up and the draft's items
// are replaced by the result. The bot keeps no dialog state; this is it.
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
        DraftNotFound,      // answer: no such draft for this user
        NotAwaitingAnswer,  // answer: the draft is not clarifying
        DraftExpired,       // answer: undecided for too long
        TooManyFollowups,   // answer: kMaxFollowups reached, start over
    };
    struct Result {
        Error error{Error::None};
        std::optional<domain::Draft> draft;
        std::string transcript;  // voice: what was heard, once recognition succeeded
        bool followup{false};    // the message answered an open draft
    };

    // Users without a timezone get dates in this zone; confirming a calendar
    // entry still asks for theirs (FR-25, TIMEZONE_REQUIRED).
    static constexpr const char* kFallbackTimezone = "Europe/Moscow";
    // A message counts as an answer only this soon after the draft last
    // changed; later it starts a new draft.
    static constexpr int kFollowupWindowMinutes = 30;
    // Answers and corrections per draft: each one makes the model input longer.
    static constexpr std::size_t kMaxFollowups = 5;

    IntakeService(std::shared_ptr<drogon::orm::DbClient> db, clients::SpeechToText& stt,
                  clients::EntryExtractor& extractor)
        : db_(std::move(db)), stt_(stt), extractor_(extractor) {}

    // `user_id` is users.id of `tg_id`, already checked by the caller; so is
    // the length of `text`. Either a new draft or an answer to the open one.
    drogon::Task<Result> fromText(std::string user_id, std::int64_t tg_id, std::string text);
    drogon::Task<Result> fromVoice(std::string user_id, std::int64_t tg_id, std::string audio);

    // `text` answers the question of draft `draft_id` (FR-10) or is the
    // correction asked for (FR-07). The draft is unchanged on any error. When
    // the model finds no entry left ("убери всё"), the draft is cancelled.
    drogon::Task<Result> answer(std::string draft_id, std::int64_t tg_id, std::string text);

   private:
    drogon::Task<Result> intake(std::string user_id, std::int64_t tg_id, std::string source, std::string text,
                                std::optional<int> voice_duration_sec);
    drogon::Task<Result> propose(std::string user_id, std::int64_t tg_id, std::string source, std::string text,
                                 std::optional<int> voice_duration_sec);
    // The user's zone, the local clock (now, or when `draft_id` was
    // created) and the expense categories.
    drogon::Task<domain::ExtractionContext> contextFor(std::int64_t tg_id, std::optional<std::string> draft_id);

    std::shared_ptr<drogon::orm::DbClient> db_;
    clients::SpeechToText& stt_;
    clients::EntryExtractor& extractor_;
};

}  // namespace vdaily::services
