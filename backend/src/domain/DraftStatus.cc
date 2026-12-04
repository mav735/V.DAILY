#include "domain/DraftStatus.h"

#include <array>

namespace vdaily::domain {

namespace {

constexpr std::array<DraftStatus, 6> kAll{DraftStatus::Received, DraftStatus::Proposed,
                                          DraftStatus::Clarifying, DraftStatus::Saved,
                                          DraftStatus::Cancelled, DraftStatus::Failed};

}  // namespace

std::string_view toCode(DraftStatus s) {
    switch (s) {
        case DraftStatus::Received: return "received";
        case DraftStatus::Proposed: return "proposed";
        case DraftStatus::Clarifying: return "clarifying";
        case DraftStatus::Saved: return "saved";
        case DraftStatus::Cancelled: return "cancelled";
        case DraftStatus::Failed: return "failed";
    }
    return {};
}

std::optional<DraftStatus> parseDraftStatus(std::string_view code) {
    for (DraftStatus s : kAll) {
        if (toCode(s) == code) return s;
    }
    return std::nullopt;
}

bool isFinal(DraftStatus s) {
    return s == DraftStatus::Saved || s == DraftStatus::Cancelled || s == DraftStatus::Failed;
}

bool canTransition(DraftStatus from, DraftStatus to) {
    using S = DraftStatus;
    switch (from) {
        case S::Received:
            return to == S::Proposed || to == S::Clarifying || to == S::Failed;
        case S::Clarifying:
            // Another question may follow the answer (amount, then timezone).
            return to == S::Proposed || to == S::Clarifying || to == S::Cancelled;
        case S::Proposed:
            // Proposed -> Proposed is an edit of one item (FR-07).
            return to == S::Proposed || to == S::Saved || to == S::Cancelled;
        case S::Saved:
        case S::Cancelled:
        case S::Failed:
            return false;
    }
    return false;
}

}  // namespace vdaily::domain
