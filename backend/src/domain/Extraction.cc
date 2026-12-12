#include "domain/Extraction.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include "domain/EntryFields.h"

namespace vdaily::domain {

namespace {

constexpr std::array<std::string_view, 7> kWeekdays{"понедельник", "вторник", "среда", "четверг",
                                                    "пятница",     "суббота", "воскресенье"};

void replaceAll(std::string& s, std::string_view from, std::string_view to) {
    for (std::size_t pos = s.find(from); pos != std::string::npos; pos = s.find(from, pos + to.size())) {
        s.replace(pos, from.size(), to);
    }
}

Json::Value nullable(const char* type) {
    Json::Value v;
    v["type"].append(type);
    v["type"].append("null");
    return v;
}

Json::Value patterned(const char* pattern) {
    Json::Value v = nullable("string");
    v["pattern"] = pattern;
    return v;
}

Json::Value oneOfValues(std::initializer_list<const char*> values, bool with_null) {
    Json::Value v = with_null ? nullable("string") : Json::Value(Json::objectValue);
    if (!with_null) v["type"] = "string";
    for (const char* value : values) v["enum"].append(value);
    if (with_null) v["enum"].append(Json::Value(Json::nullValue));
    return v;
}

// {"category": "<code>", "fields": {...all required...}, "question": string|null}
Json::Value itemShape(Category category, const std::vector<std::pair<const char*, Json::Value>>& fields) {
    Json::Value props(Json::objectValue);
    Json::Value required(Json::arrayValue);
    for (const auto& [name, schema] : fields) {
        props[name] = schema;
        required.append(name);
    }
    Json::Value fields_schema;
    fields_schema["type"] = "object";
    fields_schema["properties"] = props;
    fields_schema["required"] = required;
    fields_schema["additionalProperties"] = false;

    Json::Value item;
    item["type"] = "object";
    item["properties"]["category"]["type"] = "string";
    item["properties"]["category"]["enum"].append(std::string(toCode(category)));
    item["properties"]["fields"] = fields_schema;
    item["properties"]["question"] = nullable("string");
    item["required"].append("category");
    item["required"].append("fields");
    item["required"].append("question");
    item["additionalProperties"] = false;
    return item;
}

// The keys an error of checkFields is about: "kcal, protein_g: all four or none" -> kcal, protein_g.
std::vector<std::string> errorKeys(const std::string& error) {
    std::vector<std::string> keys;
    const std::string head = error.substr(0, error.find(':'));
    std::size_t start = 0;
    while (start <= head.size()) {
        std::size_t comma = head.find(',', start);
        if (comma == std::string::npos) comma = head.size();
        std::string key = head.substr(start, comma - start);
        key.erase(0, key.find_first_not_of(' '));
        if (!key.empty()) keys.push_back(key);
        start = comma + 1;
    }
    return keys;
}

// Model names -> entry names. Nulls are dropped: an absent field is what
// checkFields reports as missing.
Json::Value toEntryNames(Category category, const Json::Value& model) {
    Json::Value out(Json::objectValue);
    for (const auto& name : model.getMemberNames()) {
        const Json::Value& v = model[name];
        if (v.isNull()) continue;
        if (category == Category::Finance && name == "amount_rub") {
            // 1240.5 rubles -> 124050 kopecks; anything not a number is dropped.
            if (v.isNumeric() && !v.isBool()) out["amount_minor"] = Json::Int64(std::llround(v.asDouble() * 100));
        } else if (category == Category::Finance && name == "expense_category") {
            out["category"] = v;
        } else {
            out[name] = v;
        }
    }
    // Only what the category knows; checkFields would reject the rest.
    Json::Value known(Json::objectValue);
    for (const auto key : knownFields(category)) {
        const std::string k(key);
        if (out.isMember(k)) known[k] = out[k];
    }
    return known;
}

}  // namespace

std::string isoDate(long z) {
    // Howard Hinnant's civil_from_days.
    z += 719468;
    const long era = (z >= 0 ? z : z - 146096) / 146097;
    const long doe = z - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long mp = (5 * doy + 2) / 153;
    const long d = doy - (153 * mp + 2) / 5 + 1;
    const long m = mp < 10 ? mp + 3 : mp - 9;
    const long y = yoe + era * 400 + (m <= 2 ? 1 : 0);
    char buf[72];  // room for three of any long, so the compiler sees no truncation
    std::snprintf(buf, sizeof buf, "%04ld-%02ld-%02ld", y, m, d);
    return buf;
}

std::string_view weekdayName(std::string_view iso_date) {
    // 1970-01-01 was a Thursday (index 3 from Monday).
    const long days = dayNumber(iso_date);
    return kWeekdays[static_cast<std::size_t>(((days % 7) + 7 + 3) % 7)];
}

std::string calendarTable(std::string_view today, int days_back, int days_ahead) {
    const long base = dayNumber(today);
    std::string out;
    for (int delta = -days_back; delta <= days_ahead; ++delta) {
        const std::string date = isoDate(base + delta);
        out += date + " " + std::string(weekdayName(date));
        switch (delta) {
            case -2: out += " — позавчера"; break;
            case -1: out += " — вчера"; break;
            case 0: out += " — сегодня"; break;
            case 1: out += " — завтра"; break;
            case 2: out += " — послезавтра"; break;
            default: break;
        }
        if (delta != days_ahead) out += "\n";
    }
    return out;
}

std::string renderPrompt(std::string_view tmpl, const ExtractionContext& ctx) {
    std::string categories;
    for (const auto& c : ctx.expense_categories) {
        categories += (categories.empty() ? "" : "\n") + ("- " + c.code + ": " + c.title);
    }
    std::string out(tmpl);
    // The calendar goes last: its lines hold no placeholders to trip over.
    replaceAll(out, "{expense_categories}", categories);
    replaceAll(out, "{today}", ctx.today);
    replaceAll(out, "{weekday}", weekdayName(ctx.today));
    replaceAll(out, "{now}", ctx.now);
    replaceAll(out, "{timezone}", ctx.timezone);
    replaceAll(out, "{calendar}", calendarTable(ctx.today));
    return out;
}

Json::Value responseSchema(const std::vector<ExpenseCategory>& expense_categories) {
    const Json::Value date = patterned("^20[0-9]{2}-(0[1-9]|1[0-2])-(0[1-9]|[12][0-9]|3[01])$");
    const Json::Value time = patterned("^(?:[01][0-9]|2[0-3]):[0-5][0-9]$");
    const Json::Value text = nullable("string");
    const Json::Value number = nullable("number");

    Json::Value expense = nullable("string");
    for (const auto& c : expense_categories) expense["enum"].append(c.code);
    expense["enum"].append(Json::Value(Json::nullValue));

    Json::Value any(Json::arrayValue);
    any.append(itemShape(Category::Calendar, {{"title", text},
                                              {"date", date},
                                              {"time", time},
                                              {"description", text},
                                              {"remind_before_minutes", nullable("integer")}}));
    any.append(itemShape(Category::Finance,
                         {{"amount_rub", number}, {"expense_category", expense}, {"date", date}, {"description", text}}));
    Json::Value portion;
    portion["type"] = "boolean";
    any.append(itemShape(Category::Food, {{"description", text},
                                          {"date", date},
                                          {"meal_type", oneOfValues({"breakfast", "lunch", "dinner", "snack"}, true)},
                                          {"quantity", text},
                                          {"kcal", number},
                                          {"protein_g", number},
                                          {"fat_g", number},
                                          {"carbs_g", number},
                                          {"portion_assumed", portion}}));
    any.append(itemShape(Category::Task, {{"text", text}, {"due_date", date}, {"due_time", time}}));
    any.append(itemShape(Category::Journal, {{"text", text}, {"related_date", date}}));

    Json::Value schema;
    schema["type"] = "object";
    schema["properties"]["items"]["type"] = "array";
    schema["properties"]["items"]["maxItems"] = 10;
    schema["properties"]["items"]["items"]["anyOf"] = any;
    schema["required"].append("items");
    schema["additionalProperties"] = false;
    return schema;
}

std::optional<std::vector<ExtractedItem>> parseExtraction(const Json::Value& answer) {
    if (!answer.isObject() || !answer["items"].isArray()) return std::nullopt;
    std::vector<ExtractedItem> out;
    for (const auto& raw : answer["items"]) {
        if (!raw.isObject() || !raw["category"].isString() || !raw["fields"].isObject()) continue;
        const auto category = parseCategory(raw["category"].asString());
        if (!category) continue;
        ExtractedItem item;
        item.category = *category;
        item.fields = raw["fields"];
        if (raw["question"].isString()) item.question = raw["question"].asString();
        out.push_back(std::move(item));
    }
    return out;
}

ProposedItem proposeItem(const ExtractedItem& item, const std::vector<ExpenseCategory>& expense_categories) {
    Json::Value fields = toEntryNames(item.category, item.fields);
    if (item.category == Category::Finance && fields["category"].isString()) {
        const std::string code = fields["category"].asString();
        const bool known = std::any_of(expense_categories.begin(), expense_categories.end(),
                                       [&](const ExpenseCategory& c) { return c.code == code; });
        if (!known) fields.removeMember("category");
    }

    FieldsCheck check = checkFields(item.category, fields);
    // Every round removes at least one field or empties the object, which
    // always passes, so this ends.
    while (!check.ok()) {
        bool dropped = false;
        for (const auto& error : check.errors) {
            for (const auto& key : errorKeys(error)) {
                if (!fields.isMember(key)) continue;
                fields.removeMember(key);
                dropped = true;
            }
        }
        // An error not tied to a field we hold cannot be fixed by dropping one.
        if (!dropped) fields = Json::Value(Json::objectValue);
        check = checkFields(item.category, fields);
    }

    ProposedItem out;
    out.category = item.category;
    out.fields = std::move(check.fields);
    out.missing = std::move(check.missing);
    out.question = item.question;
    return out;
}

std::optional<ClarifyingQuestion> firstQuestion(const std::vector<ProposedItem>& items) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!items[i].missing.empty()) return ClarifyingQuestion{i, items[i].missing.front(), items[i].question};
        if (!items[i].question.empty()) return ClarifyingQuestion{i, "details", items[i].question};
    }
    return std::nullopt;
}

std::string userTurn(std::string_view message, const std::vector<Followup>& followups) {
    std::string out = "Сообщение:\n<<<\n" + std::string(message) + "\n>>>";
    for (std::size_t i = 0; i < followups.size(); ++i) {
        const Followup& f = followups[i];
        const std::string n = std::to_string(i + 1);
        if (f.kind == Followup::Kind::Correction) {
            out += "\n\nИсправление " + n + ":\n<<<\n" + f.answer + "\n>>>";
        } else {
            out += "\n\nВопрос " + n + ": " + f.question + "\nОтвет " + n + ":\n<<<\n" + f.answer + "\n>>>";
        }
    }
    return out;
}

std::string questionForModel(const Json::Value& question, const std::vector<DraftItem>& items) {
    if (!question.isObject()) return {};
    const std::string field = question["field"].isString() ? question["field"].asString() : std::string();
    if (field == kCorrectionField) return {};
    if (question["text"].isString() && !question["text"].asString().empty()) return question["text"].asString();

    static const std::array<std::pair<const char*, const char*>, 8> kFieldNames{{
        {"amount_minor", "сумма"}, {"category", "категория траты"}, {"date", "дата"}, {"time", "время"},
        {"title", "название"}, {"description", "описание"}, {"text", "текст"}, {"due_date", "срок"},
    }};
    std::string what = field;
    for (const auto& [code, name] : kFieldNames) {
        if (field == code) what = name;
    }
    static const std::array<const char*, 5> kEntryNames{"событие", "трата", "еда", "задача", "заметка"};
    std::string where;
    const std::string item_id = question["item_id"].isString() ? question["item_id"].asString() : std::string();
    for (const auto& item : items) {
        if (item.id != item_id) continue;
        where = " (запись " + std::to_string(item.position + 1) + ", " +
                kEntryNames.at(static_cast<std::size_t>(item.category)) + ")";
    }
    return "Не хватает: " + what + where + ".";
}

Json::Value followupsToJson(const std::vector<Followup>& followups) {
    Json::Value out(Json::arrayValue);
    for (const auto& f : followups) {
        Json::Value v;
        v["kind"] = f.kind == Followup::Kind::Correction ? "correction" : "answer";
        v["question"] = f.question;
        v["answer"] = f.answer;
        out.append(v);
    }
    return out;
}

std::vector<Followup> followupsFromJson(const Json::Value& value) {
    std::vector<Followup> out;
    if (!value.isArray()) return out;
    for (const auto& v : value) {
        if (!v.isObject()) continue;
        Followup f;
        f.kind = v["kind"].asString() == "correction" ? Followup::Kind::Correction : Followup::Kind::Answer;
        f.question = v["question"].isString() ? v["question"].asString() : std::string();
        f.answer = v["answer"].isString() ? v["answer"].asString() : std::string();
        out.push_back(std::move(f));
    }
    return out;
}

}  // namespace vdaily::domain
