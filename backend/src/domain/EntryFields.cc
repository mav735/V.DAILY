#include "domain/EntryFields.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace vdaily::domain {

namespace {

constexpr std::array<std::string_view, 4> kMealTypes{"breakfast", "lunch", "dinner", "snack"};
constexpr std::array<std::string_view, 4> kNutrition{"kcal", "protein_g", "fat_g", "carbs_g"};
// A week: longer reminders are almost surely a misheard value.
constexpr int kMaxReminderMinutes = 7 * 24 * 60;
constexpr std::size_t kMaxTextLength = 1000;  // nothing longer fits the 1000-character input (FR-27)

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

std::size_t codePoints(const std::string& s) {
    return static_cast<std::size_t>(
        std::count_if(s.begin(), s.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

class Checker {
   public:
    Checker(const Json::Value& in, FieldsCheck& out) : in_(in), out_(out) {}

    bool present(const char* key) const { return in_.isMember(key) && !in_[key].isNull(); }

    void error(const char* key, const char* what) { out_.errors.push_back(std::string(key) + ": " + what); }

    void text(const char* key, bool required) {
        if (!present(key)) {
            if (required) out_.missing.emplace_back(key);
            return;
        }
        if (!in_[key].isString()) return error(key, "must be a string");
        const std::string v = trim(in_[key].asString());
        if (v.empty()) {
            if (required) out_.missing.emplace_back(key);
            return;
        }
        if (codePoints(v) > kMaxTextLength) return error(key, "is too long");
        out_.fields[key] = v;
    }

    void date(const char* key, bool required) {
        if (!present(key)) {
            if (required) out_.missing.emplace_back(key);
            return;
        }
        if (!in_[key].isString() || !isIsoDate(in_[key].asString())) return error(key, "must be a date YYYY-MM-DD");
        out_.fields[key] = in_[key].asString();
    }

    void time(const char* key) {
        if (!present(key)) return;
        const std::string t = in_[key].isString() ? normalizeTime(in_[key].asString()) : std::string();
        if (t.empty()) return error(key, "must be a time HH:MM");
        out_.fields[key] = t;
    }

    void integer(const char* key, long long min, long long max, bool required) {
        if (!present(key)) {
            if (required) out_.missing.emplace_back(key);
            return;
        }
        const Json::Value& v = in_[key];
        if (!v.isIntegral() || v.isBool() || v.asInt64() < min || v.asInt64() > max) {
            return error(key, "must be an integer in range");
        }
        out_.fields[key] = Json::Int64(v.asInt64());
    }

    void number(const char* key, double max) {
        if (!present(key)) return;
        const Json::Value& v = in_[key];
        if (!v.isNumeric() || v.isBool() || v.asDouble() < 0 || v.asDouble() > max) {
            return error(key, "must be a non-negative number");
        }
        out_.fields[key] = v.asDouble();
    }

    void boolean(const char* key, bool fallback) {
        if (!present(key)) {
            out_.fields[key] = fallback;
            return;
        }
        if (!in_[key].isBool()) return error(key, "must be true or false");
        out_.fields[key] = in_[key].asBool();
    }

    void oneOf(const char* key, const std::string_view* first, const std::string_view* last) {
        if (!present(key)) return;
        if (!in_[key].isString() || std::find(first, last, in_[key].asString()) == last) {
            return error(key, "has an unknown value");
        }
        out_.fields[key] = in_[key].asString();
    }

   private:
    const Json::Value& in_;
    FieldsCheck& out_;
};

}  // namespace

const std::vector<std::string_view>& knownFields(Category category) {
    static const std::vector<std::string_view> calendar{"title", "date", "time", "description", "remind_before_minutes"};
    static const std::vector<std::string_view> finance{"amount_minor", "currency", "category", "description", "date"};
    static const std::vector<std::string_view> food{"description", "meal_type", "quantity", "kcal", "protein_g",
                                                    "fat_g", "carbs_g", "portion_assumed", "date"};
    static const std::vector<std::string_view> task{"text", "due_date", "due_time"};
    static const std::vector<std::string_view> journal{"text", "related_date"};
    switch (category) {
        case Category::Calendar: return calendar;
        case Category::Finance: return finance;
        case Category::Food: return food;
        case Category::Task: return task;
        case Category::Journal: return journal;
    }
    return journal;
}

FieldsCheck checkFields(Category category, const Json::Value& fields) {
    FieldsCheck out;
    if (!fields.isObject()) {
        out.errors.emplace_back("fields: must be an object");
        return out;
    }
    const auto& known = knownFields(category);
    for (const auto& name : fields.getMemberNames()) {
        if (std::find(known.begin(), known.end(), name) == known.end()) {
            out.errors.push_back(name + ": unknown field for " + std::string(toCode(category)));
        }
    }

    Checker c(fields, out);
    switch (category) {
        case Category::Calendar:
            c.text("title", true);
            c.date("date", true);
            c.time("time");
            c.text("description", false);
            c.integer("remind_before_minutes", 0, kMaxReminderMinutes, false);  // 0: when it begins
            // FR-14: "за час до" needs the hour of the event.
            if (out.fields.isMember("remind_before_minutes") && !out.fields.isMember("time")) {
                out.errors.emplace_back("remind_before_minutes: needs time");
            }
            break;
        case Category::Finance:
            // Up to 100 million rubles: anything larger is a recognition error.
            c.integer("amount_minor", 1, 10'000'000'000LL, true);
            c.text("category", true);
            c.date("date", true);
            c.text("description", false);
            if (c.present("currency") && fields["currency"] != Json::Value("RUB")) {
                out.errors.emplace_back("currency: only RUB is supported");
            }
            out.fields["currency"] = "RUB";  // SRS A-05
            break;
        case Category::Food: {
            c.text("description", true);
            c.date("date", true);
            c.oneOf("meal_type", kMealTypes.data(), kMealTypes.data() + kMealTypes.size());
            c.text("quantity", false);
            for (const auto key : kNutrition) c.number(std::string(key).c_str(), 100'000);
            const auto given = std::count_if(kNutrition.begin(), kNutrition.end(),
                                             [&](std::string_view k) { return out.fields.isMember(std::string(k)); });
            if (given != 0 && given != static_cast<long>(kNutrition.size())) {
                out.errors.emplace_back("kcal, protein_g, fat_g, carbs_g: all four or none");  // FR-18
            }
            c.boolean("portion_assumed", false);
            break;
        }
        case Category::Task:
            c.text("text", true);
            c.date("due_date", false);
            c.time("due_time");
            if (out.fields.isMember("due_time") && !out.fields.isMember("due_date")) {
                out.errors.emplace_back("due_time: needs due_date");
            }
            break;
        case Category::Journal:
            c.text("text", true);
            c.date("related_date", false);
            break;
    }
    return out;
}

bool isIsoDate(std::string_view s) {
    if (s.size() != 10 || s[4] != '-' || s[7] != '-') return false;
    for (std::size_t i : {0, 1, 2, 3, 5, 6, 8, 9}) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    const int y = std::stoi(std::string(s.substr(0, 4)));
    const int m = std::stoi(std::string(s.substr(5, 2)));
    const int d = std::stoi(std::string(s.substr(8, 2)));
    if (y < 2000 || y > 2100 || m < 1 || m > 12 || d < 1) return false;
    static constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
    return d <= kDays[m - 1] + (m == 2 && leap ? 1 : 0);
}

long dayNumber(std::string_view iso) {
    // Howard Hinnant's days_from_civil.
    long y = std::stol(std::string(iso.substr(0, 4)));
    const long m = std::stol(std::string(iso.substr(5, 2)));
    const long d = std::stol(std::string(iso.substr(8, 2)));
    y -= m <= 2 ? 1 : 0;
    const long era = y / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

const char* mainTextField(Category category) {
    switch (category) {
        case Category::Calendar: return "title";
        case Category::Finance:
        case Category::Food: return "description";
        case Category::Task:
        case Category::Journal: return "text";
    }
    return "text";
}

std::string normalizeTime(std::string_view s) {
    const auto colon = s.find(':');
    if (colon == std::string_view::npos || colon == 0 || colon > 2 || s.size() - colon - 1 != 2) return {};
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (i != colon && !std::isdigit(static_cast<unsigned char>(s[i]))) return {};
    }
    const int h = std::stoi(std::string(s.substr(0, colon)));
    const int m = std::stoi(std::string(s.substr(colon + 1)));
    if (h > 23 || m > 59) return {};
    std::string out = (h < 10 ? "0" : "") + std::to_string(h) + ":" + (m < 10 ? "0" : "") + std::to_string(m);
    return out;
}

std::string entryDate(Category category, const Json::Value& fields) {
    const char* key = "date";
    if (category == Category::Task) key = "due_date";
    if (category == Category::Journal) key = "related_date";
    return fields[key].isString() ? fields[key].asString() : std::string();
}

}  // namespace vdaily::domain
