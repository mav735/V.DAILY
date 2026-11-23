#pragma once

#include <optional>
#include <string_view>

namespace vdaily::domain {

// Lifecycle of a draft (SRS 2.5, docs/architecture.md):
//   received -> proposed | clarifying | failed
//   clarifying -> proposed | clarifying | cancelled
//   proposed -> proposed (edit) | saved (confirm) | cancelled
// saved, cancelled and failed are final.
enum class DraftStatus { Received, Proposed, Clarifying, Saved, Cancelled, Failed };

std::string_view toCode(DraftStatus s);
std::optional<DraftStatus> parseDraftStatus(std::string_view code);

bool isFinal(DraftStatus s);

// Whether a draft may move from `from` to `to`. Services check this before
// the conditional UPDATE that performs the move.
bool canTransition(DraftStatus from, DraftStatus to);

}  // namespace vdaily::domain
