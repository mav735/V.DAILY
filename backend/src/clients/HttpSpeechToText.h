#pragma once

#include <chrono>
#include <string>

#include "clients/SpeechToText.h"

namespace vdaily::clients {

// Client of the stt service (stt/server.py): POST /v1/transcribe with the raw
// audio, JSON {"text", "duration_sec"} back. Transcripts are never logged.
class HttpSpeechToText final : public SpeechToText {
   public:
    HttpSpeechToText(std::string base_url, std::chrono::seconds timeout);
    drogon::Task<Transcription> transcribe(std::string audio) override;

   private:
    std::string base_url_;
    std::chrono::seconds timeout_;
};

}  // namespace vdaily::clients
