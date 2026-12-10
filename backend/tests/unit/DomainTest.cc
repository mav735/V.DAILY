#include <drogon/drogon_test.h>

#include <string>

#include "domain/Category.h"
#include "domain/DraftStatus.h"
#include "domain/User.h"

using namespace vdaily::domain;

DROGON_TEST(category_codes_round_trip) {
    for (Category c : kAllCategories) {
        const auto parsed = parseCategory(toCode(c));
        REQUIRE(parsed.has_value());
        CHECK(*parsed == c);
    }
    CHECK(!parseCategory("shopping").has_value());
    CHECK(!parseCategory("Calendar").has_value());
    CHECK(!parseCategory("").has_value());
}

DROGON_TEST(category_display_names_are_russian_sections) {
    CHECK(std::string(displayName(Category::Calendar)) == "Календарь");
    CHECK(std::string(displayName(Category::Finance)) == "Финансы");
    CHECK(std::string(displayName(Category::Food)) == "Питание");
    CHECK(std::string(displayName(Category::Task)) == "Задачи");
    CHECK(std::string(displayName(Category::Journal)) == "Дневник");
}

DROGON_TEST(only_tasks_and_notes_may_be_undated) {
    CHECK(requiresDate(Category::Calendar));
    CHECK(requiresDate(Category::Finance));
    CHECK(requiresDate(Category::Food));
    CHECK(!requiresDate(Category::Task));
    CHECK(!requiresDate(Category::Journal));
}

DROGON_TEST(draft_status_codes_round_trip) {
    for (const char* code : {"received", "proposed", "clarifying", "saved", "cancelled", "failed"}) {
        const auto s = parseDraftStatus(code);
        REQUIRE(s.has_value());
        CHECK(std::string(toCode(*s)) == code);
    }
    CHECK(!parseDraftStatus("confirmed").has_value());
}

DROGON_TEST(draft_happy_path_and_cancel) {
    using S = DraftStatus;
    CHECK(canTransition(S::Received, S::Proposed));
    CHECK(canTransition(S::Proposed, S::Proposed));   // FR-07 edit
    CHECK(canTransition(S::Proposed, S::Saved));      // FR-08 confirm
    CHECK(canTransition(S::Proposed, S::Cancelled));  // FR-09
    CHECK(canTransition(S::Received, S::Clarifying)); // FR-10
    CHECK(canTransition(S::Clarifying, S::Proposed));
    CHECK(canTransition(S::Received, S::Failed));     // FR-26
}

DROGON_TEST(draft_cannot_skip_review_or_leave_final_state) {
    using S = DraftStatus;
    // Nothing is saved without the user seeing it (FR-08).
    CHECK(!canTransition(S::Received, S::Saved));
    CHECK(!canTransition(S::Clarifying, S::Saved));
    // FR-12: a saved draft is final; a repeated confirm is a no-op, not a transition.
    CHECK(!canTransition(S::Saved, S::Saved));
    CHECK(!canTransition(S::Saved, S::Cancelled));
    CHECK(!canTransition(S::Cancelled, S::Proposed));
    CHECK(!canTransition(S::Failed, S::Proposed));
    CHECK(isFinal(S::Saved));
    CHECK(isFinal(S::Cancelled));
    CHECK(isFinal(S::Failed));
    CHECK(!isFinal(S::Proposed));
    CHECK(!isFinal(S::Clarifying));
    CHECK(!isFinal(S::Received));
}

DROGON_TEST(timezone_name_shape) {
    for (const char* ok : {"Europe/Moscow", "UTC", "Asia/Yekaterinburg", "America/Argentina/Buenos_Aires",
                           "Etc/GMT+3", "America/Port-au-Prince"}) {
        CHECK(looksLikeTimezone(ok));
    }
    for (const char* bad : {"", "/Europe", "Europe/", "Europe//Moscow", "../etc/passwd", "Europe/Moscow;DROP",
                            "posix/Europe/Moscow", "right/UTC", "Москва"}) {
        CHECK(!looksLikeTimezone(bad));
    }
}
