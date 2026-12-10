#pragma once

#include <drogon/utils/coroutine.h>

#include <string>

namespace vdaily::clients {

// What speech recognition made of one voice message.
struct Transcription {
    enum class Status {
        Ok,        // text is set; it may be empty when there was no speech
        BadAudio,  // the file is not audio the recognizer can decode
        TooLong,   // longer than the recognizer accepts (STT_MAX_SECONDS)
        Failed,    // unreachable, timed out or broken: try again later (FR-26)
    };
    Status status{Status::Failed};
    std::string text;  // punctuated, numbers as digits: "Потратил 500 рублей на такси."
    double duration_sec{0};
};

// Speech recognition, behind an interface so the engine can be replaced
// (self-hosted GigaAM today, an external API later) without touching the
// drafts pipeline. Implementations never throw: failures are a Status.
class SpeechToText {
   public:
    virtual ~SpeechToText() = default;
    virtual drogon::Task<Transcription> transcribe(std::string audio) = 0;
};

// The process-wide recognizer: the stt service at AppConfig::stt_url.
SpeechToText& speechToText();

}  // namespace vdaily::clients
