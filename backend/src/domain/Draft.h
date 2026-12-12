#pragma once

#include <json/json.h>

#include <optional>
#include <string>
#include <vector>

#include "domain/Category.h"
#include "domain/DraftStatus.h"

namespace vdaily::domain {

// One proposed entry of a draft (draft_items).
struct DraftItem {
    std::string id;
    int position{0};
    Category category{Category::Journal};
    Json::Value fields{Json::objectValue};
    std::vector<std::string> missing;  // required fields still empty (FR-10)
    bool edited{false};                // changed by the user (M-03)
};

// What the user said after the message, before deciding (FR-07, FR-10):
// an answer to the draft's question, or a correction after «Исправить». The
// model re-reads the message with every follow-up (drafts.followups).
struct Followup {
    enum class Kind { Answer, Correction };
    Kind kind{Kind::Answer};
    std::string question;  // what was asked, in words; "" for a correction
    std::string answer;    // the user's text or voice transcript
};

// The question a draft shows after «Исправить»: free text that changes any
// entry. Confirm is still allowed: the entries are the ones last proposed.
inline constexpr const char* kCorrectionField = "correction";

// One incoming message and its proposed entries (drafts).
struct Draft {
    std::string id;
    std::string user_id;
    DraftStatus status{DraftStatus::Received};
    std::string source;              // "text" | "voice"
    std::optional<std::string> input_text;  // message text or voice transcript
    Json::Value question;            // null unless clarifying
    std::vector<Followup> followups; // in the order they were given
    bool expired{false};             // expires_at has passed
    std::vector<DraftItem> items;    // by position
};

}  // namespace vdaily::domain
