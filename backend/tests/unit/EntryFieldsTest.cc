#include <drogon/drogon_test.h>

#include <algorithm>
#include <memory>
#include <string>

#include "domain/EntryFields.h"

using namespace vdaily::domain;

namespace {

Json::Value json(const std::string& text) {
    Json::Value root;
    Json::CharReaderBuilder b;
    std::string errs;
    std::unique_ptr<Json::CharReader> r(b.newCharReader());
    r->parse(text.data(), text.data() + text.size(), &root, &errs);
    return root;
}

bool has(const std::vector<std::string>& v, const std::string& x) { return std::find(v.begin(), v.end(), x) != v.end(); }

}  // namespace

DROGON_TEST(calendar_event_of_the_prd_scenario) {
    const auto c = checkFields(Category::Calendar,
                               json(R"({"title":" Встреча с Андреем ","date":"2026-10-13","time":"9:05"})"));
    CHECK(c.ok());
    CHECK(c.missing.empty());
    CHECK(c.fields["title"].asString() == "Встреча с Андреем");
    CHECK(c.fields["time"].asString() == "09:05");
    CHECK(entryDate(Category::Calendar, c.fields) == "2026-10-13");
}

DROGON_TEST(missing_required_fields_are_reported_not_rejected) {
    // FR-10: "Потратил на такси" has no amount.
    const auto f = checkFields(Category::Finance, json(R"({"description":"такси","category":"transport","date":"2026-10-12"})"));
    CHECK(f.ok());
    CHECK(f.missing == std::vector<std::string>{"amount_minor"});
    CHECK(f.fields["currency"].asString() == "RUB");

    const auto t = checkFields(Category::Task, json(R"({"text":"   "})"));
    CHECK(t.ok());
    CHECK(has(t.missing, "text"));
}

DROGON_TEST(wrong_values_are_errors) {
    CHECK(!checkFields(Category::Finance, json(R"({"amount_minor":0,"category":"x","date":"2026-10-12"})")).ok());
    CHECK(!checkFields(Category::Finance, json(R"({"amount_minor":"500","category":"x","date":"2026-10-12"})")).ok());
    CHECK(!checkFields(Category::Finance, json(R"({"amount_minor":500,"currency":"USD","category":"x","date":"2026-10-12"})")).ok());
    CHECK(!checkFields(Category::Calendar, json(R"({"title":"x","date":"2026-02-30"})")).ok());
    CHECK(!checkFields(Category::Calendar, json(R"({"title":"x","date":"2026-10-13","time":"25:00"})")).ok());
    // FR-14: a reminder needs the event's time.
    CHECK(!checkFields(Category::Calendar, json(R"({"title":"x","date":"2026-10-13","remind_before_minutes":60})")).ok());
    CHECK(!checkFields(Category::Task, json(R"({"text":"x","due_time":"10:00"})")).ok());
    CHECK(!checkFields(Category::Food, json(R"({"description":"суп","date":"2026-10-12","meal_type":"brunch"})")).ok());
    CHECK(!checkFields(Category::Journal, json(R"({"text":"x","mood":"good"})")).ok());  // unknown field
    CHECK(!checkFields(Category::Journal, json("[]")).ok());
}

DROGON_TEST(reminder_offset_range) {
    // FR-14: from "в 10:00" itself (0) up to a week before.
    const auto with = [](int minutes) {
        Json::Value f = json(R"({"title":"x","date":"2026-10-13","time":"10:00"})");
        f["remind_before_minutes"] = minutes;
        return checkFields(Category::Calendar, f);
    };
    CHECK(with(0).ok());
    CHECK(with(0).fields["remind_before_minutes"].asInt() == 0);
    CHECK(with(7 * 24 * 60).ok());
    CHECK(!with(-1).ok());
    CHECK(!with(7 * 24 * 60 + 1).ok());
}

DROGON_TEST(nutrition_all_four_or_none) {
    // FR-18.
    const auto all = checkFields(Category::Food, json(R"({"description":"борщ","date":"2026-10-12",
        "kcal":250,"protein_g":10.5,"fat_g":9,"carbs_g":30,"portion_assumed":true})"));
    CHECK(all.ok());
    CHECK(all.fields["portion_assumed"].asBool());
    const auto none = checkFields(Category::Food, json(R"({"description":"борщ","date":"2026-10-12"})"));
    CHECK(none.ok());
    CHECK(!none.fields["portion_assumed"].asBool());
    CHECK(!checkFields(Category::Food, json(R"({"description":"борщ","date":"2026-10-12","kcal":250})")).ok());
}

DROGON_TEST(undated_task_and_note) {
    const auto t = checkFields(Category::Task, json(R"({"text":"Оплатить интернет"})"));  // FR-16
    CHECK(t.ok());
    CHECK(t.missing.empty());
    CHECK(entryDate(Category::Task, t.fields).empty());
    CHECK(entryDate(Category::Journal, json(R"({"text":"x","related_date":"2026-10-14"})")) == "2026-10-14");
}

DROGON_TEST(dates_and_times) {
    CHECK(isIsoDate("2028-02-29"));
    CHECK(!isIsoDate("2026-02-29"));
    CHECK(!isIsoDate("2026-13-01"));
    CHECK(!isIsoDate("26-10-13"));
    CHECK(!isIsoDate("1999-12-31"));
    CHECK(normalizeTime("0:00") == "00:00");
    CHECK(normalizeTime("23:59") == "23:59");
    CHECK(normalizeTime("24:00").empty());
    CHECK(normalizeTime("15").empty());
    CHECK(normalizeTime("15:0").empty());
    CHECK(dayNumber("1970-01-01") == 0);
    CHECK(dayNumber("2026-10-14") - dayNumber("2026-10-13") == 1);
    CHECK(dayNumber("2027-01-01") - dayNumber("2026-01-01") == 365);
}
