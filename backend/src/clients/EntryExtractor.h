#pragma once

#include <drogon/utils/coroutine.h>

#include <string>
#include <vector>

#include "domain/Extraction.h"

namespace vdaily::clients {

// What the language model made of one message.
struct Extraction {
    enum class Status {
        Ok,      // items is the model's answer; it may be empty (nothing to record)
        Failed,  // unreachable, timed out or answered something unusable (FR-26)
    };
    Status status{Status::Failed};
    std::vector<domain::ExtractedItem> items;
};

// Entry extraction (FR-04, FR-05) behind an interface, so the model can be
// replaced (a local Qwen today, a hosted API later) without touching the
// drafts pipeline. Implementations never throw: failures are a Status.
class EntryExtractor {
   public:
    virtual ~EntryExtractor() = default;
    // `user_turn` is domain::userTurn(): the message or voice transcript and
    // any follow-ups. User text, never logged.
    virtual drogon::Task<Extraction> extract(std::string user_turn, domain::ExtractionContext context) = 0;
};

// The process-wide extractor: the OpenAI-compatible API at AppConfig::llm_url.
EntryExtractor& entryExtractor();

}  // namespace vdaily::clients
