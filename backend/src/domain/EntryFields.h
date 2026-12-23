#pragma once

#include <json/json.h>

#include <string>
#include <string_view>
#include <vector>

#include "domain/Category.h"

namespace vdaily::domain {

// Field rules of the five categories (SRS 2.4, docs/api/openapi.yaml EntryFields).
//
//   calendar  title*, date*, time, description, remind_before_minutes (needs time;
//             0: when the event begins)
//   finance   amount_minor* (> 0, kopecks), category* (expense category code),
//             date*, currency (RUB only), description
//   food      description*, date*, meal_type, quantity, kcal, protein_g, fat_g,
//             carbs_g (all four or none), portion_assumed
//   task      text*, due_date, due_time (needs due_date)
//   journal   text*, related_date
//
// * required to save. A missing required field is not an error: it blocks
// confirm and is reported in `missing` so the bot can ask for it (FR-10).
struct FieldsCheck {
    // Known fields only, values normalized ("15:00", trimmed strings,
    // currency filled in, empty strings dropped).
    Json::Value fields{Json::objectValue};
    std::vector<std::string> missing;
    // Wrong types or values, e.g. "amount_minor: must be a positive integer".
    std::vector<std::string> errors;

    bool ok() const { return errors.empty(); }
};

FieldsCheck checkFields(Category category, const Json::Value& fields);

// The fields a category knows, for carrying values over when the user moves
// an entry to another category (FR-07).
const std::vector<std::string_view>& knownFields(Category category);

// "2026-10-13": a real calendar date, years 2000..2100.
bool isIsoDate(std::string_view s);

// Days since 1970-01-01 of a valid isIsoDate() string.
long dayNumber(std::string_view iso_date);

// The field holding an entry's main text: title, description or text. Kept
// when the user moves an entry to another category.
const char* mainTextField(Category category);

// "15:00" or "9:05" -> "15:00", "09:05"; empty when not a valid time.
std::string normalizeTime(std::string_view s);

// The local day an entry belongs to (entries.entry_date), or "" for an
// undated task or note.
std::string entryDate(Category category, const Json::Value& fields);

}  // namespace vdaily::domain
