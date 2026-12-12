#pragma once

#include <json/json.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "domain/Category.h"
#include "domain/Draft.h"

namespace vdaily::domain {

// Turning one message into proposed entries (FR-04, FR-05, FR-10). The
// language model fills a JSON schema; everything here is plain functions
// around that call, so the rules are testable without a model:
//
//   ExtractionContext --renderPrompt/responseSchema--> model
//   model answer --parseExtraction--> ExtractedItem --proposeItem--> ProposedItem
//   ProposedItems --firstQuestion--> what to ask, if anything
//
// The model sees its own field names where the entry names were ambiguous:
// amount_rub (the model counts rubles, not kopecks) and expense_category
// (`category` collided with the entry type, and the expense code "food"
// with the category food).

struct ExpenseCategory {
    std::string code;   // expense_categories.code
    std::string title;  // shown to the model next to the code
};

// What the model needs besides the message, in the user's own zone.
struct ExtractionContext {
    std::string today;     // local date YYYY-MM-DD
    std::string now;       // local time HH:MM
    std::string timezone;  // IANA name the date and time are in
    std::vector<ExpenseCategory> expense_categories;
};

// One entry as the model returned it, fields under the model's names.
struct ExtractedItem {
    Category category{Category::Journal};
    Json::Value fields{Json::objectValue};
    std::string question;  // the model's question to the user, "" if none
};

// An entry ready to be stored as a draft item.
struct ProposedItem {
    Category category{Category::Journal};
    Json::Value fields{Json::objectValue};  // checkFields-normalized
    std::vector<std::string> missing;       // required fields still empty
    std::string question;
};

// The one question a clarifying draft shows.
struct ClarifyingQuestion {
    std::size_t index{0};  // of the item in the proposed list
    std::string field;     // first missing field, or "details" for the model's own question
    std::string text;      // the model's wording; "" lets the bot use its own
};

// The prompt template with {expense_categories}, {calendar}, {today},
// {weekday}, {now} and {timezone} filled in.
std::string renderPrompt(std::string_view tmpl, const ExtractionContext& ctx);

// "2026-12-03 четверг" lines from `days_back` before `today` to `days_ahead`
// after it, with «сегодня», «завтра»... marks: the model looks dates up here
// instead of counting weekdays itself.
std::string calendarTable(std::string_view today, int days_back = 7, int days_ahead = 21);

// The inverse of dayNumber(): days since 1970-01-01 -> "YYYY-MM-DD".
std::string isoDate(long day_number);

// Russian weekday name of a valid ISO date: "понедельник"...
std::string_view weekdayName(std::string_view iso_date);

// JSON schema of the answer: {"items": [one of five item shapes]}. Expense
// codes become an enum, so a model that honours the schema cannot invent one.
Json::Value responseSchema(const std::vector<ExpenseCategory>& expense_categories);

// Reads the model's answer. Items of an unknown category or with a malformed
// shape are skipped; nullopt only when the answer as a whole is not an
// {"items": [...]} object.
std::optional<std::vector<ExtractedItem>> parseExtraction(const Json::Value& answer);

// Model names to entry fields (rubles to kopecks, expense_category to
// category), then checkFields. A value checkFields rejects is dropped rather
// than failing the message: the model is not trusted, and a dropped required
// value turns into a question (FR-10).
ProposedItem proposeItem(const ExtractedItem& item, const std::vector<ExpenseCategory>& expense_categories);

// The first item that misses a required field or carries a question; nullopt
// when the draft can go straight to review.
std::optional<ClarifyingQuestion> firstQuestion(const std::vector<ProposedItem>& items);

// The user turn of a model request: the message between <<< and >>>, then
// every follow-up in order, each answer between its own brackets. The model
// returns the whole list of entries again, follow-ups applied.
std::string userTurn(std::string_view message, const std::vector<Followup>& followups);

// The open question of a clarifying draft in words, for the model: its own
// wording, or which field of which entry is missing ("" for a correction).
std::string questionForModel(const Json::Value& question, const std::vector<DraftItem>& items);

// drafts.followups <-> Followup. Unknown kinds read as answers.
Json::Value followupsToJson(const std::vector<Followup>& followups);
std::vector<Followup> followupsFromJson(const Json::Value& value);

}  // namespace vdaily::domain
