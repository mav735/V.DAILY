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

// One incoming message and its proposed entries (drafts).
struct Draft {
    std::string id;
    std::string user_id;
    DraftStatus status{DraftStatus::Received};
    std::string source;              // "text" | "voice"
    std::optional<std::string> input_text;  // message text or voice transcript
    Json::Value question;            // null unless clarifying
    bool expired{false};             // expires_at has passed
    std::vector<DraftItem> items;    // by position
};

}  // namespace vdaily::domain
