#include "bot/Bot.h"

#include <trantor/utils/Logger.h>

#include <cmath>
#include <string_view>

#include "resources/Catalog.h"

namespace vdaily::tgbot::bot {

namespace {

using backend::Reply;
using resources::Catalog;
using telegram::Update;

// FR-27: one limit for text and transcripts; the backend enforces it.
constexpr std::string_view kMessageLimit = "1000";
constexpr std::string_view kTimezonePrefix = "tz:";
// "z:<index in the zone list>:<draft id>": pick a zone, then save that draft.
constexpr std::string_view kTimezoneForDraftPrefix = "z:";
// "d:<s|e|c>:<draft id>": a button of a draft card.
constexpr std::string_view kDraftPrefix = "d:";
constexpr const char* kCorrectionField = "correction";

// A backend UUID: 36 characters of hex digits and dashes.
bool isDraftId(std::string_view id) {
    if (id.size() != 36) return false;
    for (const char ch : id) {
        const bool hex = (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
        if (!hex && ch != '-') return false;
    }
    return true;
}

std::string categoryName(const std::string& code) {
    if (code == "calendar" || code == "finance" || code == "food" || code == "task" || code == "journal") {
        return Catalog::instance().render("category_" + code);
    }
    return code;
}

// ", 16.12.2026" for a date field, "" when there is none.
std::string datePart(const Json::Value& v, const char* prefix = ", ") {
    return v.isString() ? prefix + formatDate(v.asString()) : std::string();
}

// ", ≈320 ккал (Б 12, Ж 15, У 31), порция примерная": estimates, and said so
// (FR-18). "" when the meal has none.
std::string nutritionPart(const Json::Value& f) {
    if (!f["kcal"].isNumeric()) return {};
    const auto rounded = [&f](const char* key) { return std::to_string(std::lround(f[key].asDouble())); };
    std::string out = ", ≈" + rounded("kcal") + " ккал";
    if (f["protein_g"].isNumeric() && f["fat_g"].isNumeric() && f["carbs_g"].isNumeric()) {
        out += " (Б " + rounded("protein_g") + ", Ж " + rounded("fat_g") + ", У " + rounded("carbs_g") + ")";
    }
    if (f["portion_assumed"].isBool() && f["portion_assumed"].asBool()) out += ", порция примерная";
    return out;
}

// One line per proposed entry: "• Финансы: 500 ₽ такси".
std::string itemLine(const Json::Value& item) {
    const std::string category = item["category"].asString();
    const Json::Value& f = item["fields"];
    std::string summary;
    if (category == "finance") {
        if (f["amount_minor"].isIntegral()) summary = formatRubles(f["amount_minor"].asInt64());
        if (f["description"].isString()) summary += (summary.empty() ? "" : " ") + f["description"].asString();
    } else if (category == "calendar") {
        summary = f["title"].asString() + datePart(f["date"]);
        if (f["time"].isString()) summary += " " + f["time"].asString();
        // FR-14: shown before saving, so a missed or misheard reminder is noticed.
        if (f["remind_before_minutes"].isIntegral()) {
            const int minutes = f["remind_before_minutes"].asInt();
            summary += minutes == 0 ? ", напомню в это время" : ", напомню за " + formatMinutes(minutes);
        }
    } else if (category == "food") {
        summary = f["description"].asString();
        summary += nutritionPart(f);
    } else if (category == "task") {
        summary = f["text"].asString() + datePart(f["due_date"], ", до ");
    } else {
        summary = f["text"].asString();
    }
    return "• " + categoryName(category) + (summary.empty() ? "" : ": " + summary);
}

// The question of a clarifying draft: the model's wording, or ours for the
// missing field (FR-10).
std::string questionText(const Json::Value& question) {
    if (question["text"].isString() && !question["text"].asString().empty()) return question["text"].asString();
    const std::string field = question["field"].asString();
    for (const char* known : {"amount_minor", "category", "date", "title", "description", "text"}) {
        if (field == known) return Catalog::instance().render("ask_" + field);
    }
    return Catalog::instance().render("ask_details");
}

std::string itemsList(const Json::Value& items) {
    std::string out;
    for (const auto& item : items) out += (out.empty() ? "" : "\n") + itemLine(item);
    return out;
}

telegram::Button draftButton(const char* key, char action, const std::string& draft_id) {
    return telegram::Button{Catalog::instance().render(key), draftButtonData(action, draft_id), ""};
}

// "Распознал: «…»\n\n" before the answer to a voice message.
std::string heardPrefix(const Json::Value& body) {
    if (!body["transcript"].isString()) return {};
    return Catalog::instance().render("voice_heard", {{"text", body["transcript"].asString()}}) + "\n\n";
}

}  // namespace

std::string formatDate(const std::string& iso) {
    if (iso.size() != 10 || iso[4] != '-' || iso[7] != '-') return iso;
    return iso.substr(8, 2) + "." + iso.substr(5, 2) + "." + iso.substr(0, 4);
}

std::string formatRubles(std::int64_t amount_minor) {
    std::string out = std::to_string(amount_minor / 100);
    if (const std::int64_t kop = amount_minor % 100; kop != 0) {
        out += kop < 10 ? ",0" : ",";
        out += std::to_string(kop);
    }
    return out + " ₽";
}

std::string formatMinutes(int minutes) {
    std::string out;
    const auto add = [&out](int n, const char* unit) {
        if (n > 0) out += (out.empty() ? "" : " ") + std::to_string(n) + " " + unit;
    };
    add(minutes / (24 * 60), "дн");
    add(minutes / 60 % 24, "ч");
    add(minutes % 60, "мин");
    return out;
}

std::string draftButtonData(char action, const std::string& draft_id) {
    return std::string(kDraftPrefix) + action + ":" + draft_id;
}

std::string savedText(const Json::Value& items) {
    return Catalog::instance().render("draft_saved", {{"items", itemsList(items)}});
}

Answer draftCard(const Json::Value& draft, bool updated) {
    const Catalog& c = Catalog::instance();
    const std::string id = draft["id"].asString();
    const std::string status = draft["status"].asString();
    if (status == "saved") return {savedText(draft["items"]), {}};
    // After a follow-up: the user asked to drop every entry.
    if (status == "cancelled") return {c.render(updated ? "draft_all_removed" : "draft_cancelled"), {}};

    Answer card{c.render(updated ? "draft_updated" : "draft_proposed", {{"items", itemsList(draft["items"])}}), {}};
    if (status == "proposed") {
        card.keyboard = {{draftButton("button_save", 's', id), draftButton("button_edit", 'e', id)},
                         {draftButton("button_cancel", 'c', id)}};
    } else if (status == "clarifying") {
        // FR-07: after «Исправить» the next message is the correction; the
        // entries as shown can still be saved.
        if (draft["question"]["field"].asString() == kCorrectionField) {
            card.text += "\n\n" + c.render("ask_correction");
            card.keyboard = {{draftButton("button_save_as_is", 's', id)}, {draftButton("button_cancel", 'c', id)}};
        } else {
            // FR-10: nothing is saved until the answer.
            card.text += "\n\n" + questionText(draft["question"]);
            card.keyboard = {{draftButton("button_cancel", 'c', id)}};
        }
    }
    return card;
}

Answer describeDraftReply(const Reply& reply) {
    const Catalog& c = Catalog::instance();
    if (reply.ok()) {
        Answer card = draftCard(reply.body, reply.status == 200);
        card.text = heardPrefix(reply.body) + card.text;
        return card;
    }
    if (reply.code == "NOTHING_TO_SAVE") return {heardPrefix(reply.body) + c.render("nothing_found"), {}};
    if (reply.code == "MESSAGE_TOO_LONG") return {c.render("message_too_long", {{"limit", kMessageLimit}}), {}};
    if (reply.code == "TRANSCRIPT_TOO_LONG") return {c.render("transcript_too_long", {{"limit", kMessageLimit}}), {}};
    if (reply.code == "EMPTY_MESSAGE") return {c.render("empty_message"), {}};
    if (reply.code == "SPEECH_NOT_RECOGNIZED") return {c.render("speech_not_recognized"), {}};
    if (reply.code == "VOICE_TOO_LONG") return {c.render("voice_too_big"), {}};
    switch (reply.status) {
        case 413: return {c.render("voice_too_big"), {}};
        case 429: return {c.render("rate_limited"), {}};
        case 422:
        case 502: return {heardPrefix(reply.body) + c.render("processing_failed"), {}};  // FR-26
        default: return {c.render("internal_error"), {}};
    }
}

Bot::Bot(telegram::TelegramApi& tg, backend::BackendApi& backend, Settings settings)
    : tg_(tg), backend_(backend), settings_(std::move(settings)) {}

void Bot::handle(const Update& u) {
    try {
        switch (u.kind) {
            case Update::Kind::Command:
                if (u.command == "start") onStart(u);
                else if (u.command == "timezone") askTimezone(u.chat_id);
                else onHelp(u);
                break;
            case Update::Kind::Callback: onCallback(u); break;
            case Update::Kind::Text: onText(u); break;
            case Update::Kind::Voice: onVoice(u); break;
            case Update::Kind::Unsupported:
                tg_.sendMessage(u.chat_id, Catalog::instance().render("unsupported"));
                break;
            case Update::Kind::Ignored: break;
        }
    } catch (const backend::BackendUnavailable& e) {
        LOG_ERROR << "bot: backend unavailable for tg_id=" << u.tg_id << ": " << e.what();
        try {
            tg_.sendMessage(u.chat_id, Catalog::instance().render("internal_error"));
        } catch (const std::exception&) {
        }
    } catch (const std::exception& e) {
        LOG_ERROR << "bot: update " << u.update_id << " of tg_id=" << u.tg_id << " failed: " << e.what();
    }
}

backend::Profile Bot::profileOf(const Update& u) const {
    return {u.tg_id, u.username, u.first_name, u.language_code};
}

Reply Bot::withUser(const Update& u, const std::function<Reply()>& call) {
    Reply reply = call();
    if (reply.status == 404 && reply.code == "USER_NOT_FOUND") {
        const Reply started = backend_.startUser(profileOf(u));
        if (started.ok()) reply = call();
    }
    return reply;
}

telegram::Keyboard Bot::appKeyboard() const {
    if (settings_.miniapp_url.empty()) return {};
    return {{telegram::Button{Catalog::instance().render("open_app_button"), "", settings_.miniapp_url}}};
}

telegram::Keyboard Bot::timezoneKeyboard(const std::string& draft_id) const {
    telegram::Keyboard kb;
    const auto& zones = Catalog::instance().timezones();
    for (std::size_t i = 0; i < zones.size(); ++i) {
        if (kb.empty() || kb.back().size() == 2) kb.emplace_back();
        // With a draft the zone goes by its index: a zone name and a UUID
        // together could pass Telegram's 64 bytes.
        const std::string data = draft_id.empty()
                                     ? std::string(kTimezonePrefix) + zones[i].zone
                                     : std::string(kTimezoneForDraftPrefix) + std::to_string(i) + ":" + draft_id;
        kb.back().push_back(telegram::Button{zones[i].label, data, ""});
    }
    return kb;
}

void Bot::onStart(const Update& u) {
    const Reply reply = backend_.startUser(profileOf(u));
    if (!reply.ok()) {
        LOG_ERROR << "bot: users/start for tg_id=" << u.tg_id << " answered " << reply.status << " " << reply.code;
        tg_.sendMessage(u.chat_id, Catalog::instance().render("internal_error"));
        return;
    }
    const std::string name = u.first_name.value_or(u.username.value_or("друг"));
    const char* welcome = settings_.miniapp_url.empty() ? "welcome_no_app" : "welcome";
    tg_.sendMessage(u.chat_id, Catalog::instance().render(welcome, {{"name", name}}), appKeyboard());
    LOG_INFO << "bot: /start tg_id=" << u.tg_id << (reply.status == 201 ? " (new user)" : "");
    if (reply.body["timezone"].isNull()) askTimezone(u.chat_id);
}

void Bot::onHelp(const Update& u) {
    tg_.sendMessage(u.chat_id, Catalog::instance().render("help"), appKeyboard());
}

void Bot::askTimezone(std::int64_t chat_id, const std::string& draft_id) {
    const char* key = draft_id.empty() ? "ask_timezone" : "timezone_before_save";
    tg_.sendMessage(chat_id, Catalog::instance().render(key), timezoneKeyboard(draft_id));
}

void Bot::onCallback(const Update& u) {
    const std::string& data = u.callback_data;
    const auto& zones = Catalog::instance().timezones();
    if (data.rfind(kDraftPrefix, 0) == 0 && data.size() == kDraftPrefix.size() + 2 + 36 && data[3] == ':' &&
        isDraftId(std::string_view(data).substr(4))) {
        onDraftButton(u, data.substr(2, 1), data.substr(4));
        return;
    }
    if (data.rfind(kTimezoneForDraftPrefix, 0) == 0) {
        const std::size_t colon = data.find(':', kTimezoneForDraftPrefix.size());
        if (colon != std::string::npos && colon > kTimezoneForDraftPrefix.size() && colon <= 4 &&
            isDraftId(std::string_view(data).substr(colon + 1))) {
            const std::string index = data.substr(kTimezoneForDraftPrefix.size(), colon - kTimezoneForDraftPrefix.size());
            if (index.find_first_not_of("0123456789") == std::string::npos) {
                const std::size_t i = std::stoul(index);
                if (i < zones.size()) {
                    onTimezoneButton(u, zones[i].zone, data.substr(colon + 1));
                    return;
                }
            }
        }
    }
    if (data.rfind(kTimezonePrefix, 0) == 0) {
        const std::string zone = data.substr(kTimezonePrefix.size());
        for (const auto& tz : zones) {
            if (tz.zone == zone) {
                onTimezoneButton(u, zone, {});
                return;
            }
        }
    }
    tg_.answerCallbackQuery(u.callback_id);  // stale or foreign button: just stop the spinner
}

void Bot::onTimezoneButton(const Update& u, const std::string& zone, const std::string& draft_id) {
    const Catalog& c = Catalog::instance();
    const Reply reply = withUser(u, [&] { return backend_.setTimezone(u.tg_id, zone); });
    if (!reply.ok()) {
        LOG_ERROR << "bot: set timezone for tg_id=" << u.tg_id << " answered " << reply.status << " " << reply.code;
        tg_.answerCallbackQuery(u.callback_id, c.render("internal_error"));
        return;
    }
    const std::string saved_zone = c.render("timezone_saved", {{"label", c.timezoneLabel(zone)}});
    // FR-25: the zone was asked to save a draft; save it with the same tap.
    Reply confirmed;
    if (!draft_id.empty() && saveDraft(u, draft_id, confirmed)) {
        tg_.answerCallbackQuery(u.callback_id, c.render("toast_saved"));
        tg_.editMessageText(u.chat_id, u.message_id, saved_zone + "\n\n" + savedText(confirmed.body["items"]),
                            appKeyboard());
        return;
    }
    tg_.answerCallbackQuery(u.callback_id, c.render("timezone_saved_toast"));
    tg_.editMessageText(u.chat_id, u.message_id, saved_zone);
}

bool Bot::saveDraft(const Update& u, const std::string& draft_id, Reply& out) {
    out = backend_.confirmDraft(u.tg_id, draft_id);
    LOG_INFO << "bot: confirm by tg_id=" << u.tg_id << " -> " << out.status << " " << out.code;
    return out.ok();
}

void Bot::onDraftButton(const Update& u, const std::string& action, const std::string& draft_id) {
    const Catalog& c = Catalog::instance();
    Reply reply;
    if (action == "s") {  // FR-08, FR-12: a repeated tap gets the same saved entries
        if (saveDraft(u, draft_id, reply)) {
            tg_.answerCallbackQuery(u.callback_id, c.render("toast_saved"));
            tg_.editMessageText(u.chat_id, u.message_id, savedText(reply.body["items"]), appKeyboard());
            return;
        }
        if (reply.code == "TIMEZONE_REQUIRED") {  // FR-25
            tg_.answerCallbackQuery(u.callback_id);
            askTimezone(u.chat_id, draft_id);
            return;
        }
    } else if (action == "e") {  // FR-07
        reply = backend_.correctDraft(u.tg_id, draft_id);
        if (reply.ok()) {
            tg_.answerCallbackQuery(u.callback_id);
            const Answer card = draftCard(reply.body);
            tg_.editMessageText(u.chat_id, u.message_id, card.text, card.keyboard);
            return;
        }
    } else if (action == "c") {  // FR-09
        reply = backend_.cancelDraft(u.tg_id, draft_id);
        if (reply.ok()) {
            tg_.answerCallbackQuery(u.callback_id, c.render("toast_cancelled"));
            tg_.editMessageText(u.chat_id, u.message_id, c.render("draft_cancelled"));
            return;
        }
    } else {
        tg_.answerCallbackQuery(u.callback_id);
        return;
    }

    if (reply.code == "DRAFT_EXPIRED" || reply.code == "DRAFT_NOT_FOUND") {
        tg_.answerCallbackQuery(u.callback_id);
        tg_.editMessageText(u.chat_id, u.message_id, c.render("draft_expired"));
        return;
    }
    if (reply.code == "DRAFT_NOT_EDITABLE" || reply.code == "DRAFT_INCOMPLETE") {
        refreshCard(u, draft_id);
        return;
    }
    LOG_ERROR << "bot: draft button " << action << " of tg_id=" << u.tg_id << " answered " << reply.status << " "
              << reply.code;
    tg_.answerCallbackQuery(u.callback_id, c.render("internal_error"));
}

void Bot::refreshCard(const Update& u, const std::string& draft_id) {
    const Catalog& c = Catalog::instance();
    const Reply draft = backend_.getDraft(u.tg_id, draft_id);
    if (!draft.ok()) {
        tg_.answerCallbackQuery(u.callback_id);
        tg_.editMessageText(u.chat_id, u.message_id, c.render("draft_expired"));
        return;
    }
    const std::string status = draft.body["status"].asString();
    const bool question = status == "clarifying" && draft.body["question"]["field"].asString() != kCorrectionField;
    tg_.answerCallbackQuery(u.callback_id, question ? c.render("toast_answer_first") : std::string());
    const Answer card = draftCard(draft.body);
    tg_.editMessageText(u.chat_id, u.message_id, card.text, card.keyboard);
}

void Bot::onText(const Update& u) {
    processDraft(u, "text", [&] { return backend_.createTextDraft(u.tg_id, u.text); });
}

void Bot::onVoice(const Update& u) {
    if (u.file_size > settings_.max_voice_bytes) {
        tg_.sendMessage(u.chat_id, Catalog::instance().render("voice_too_big"));
        return;
    }
    processDraft(u, "voice", [&] {
        const std::string ogg = tg_.downloadFile(u.file_id);
        return backend_.createVoiceDraft(u.tg_id, u.duration_sec, ogg);
    });
}

void Bot::processDraft(const Update& u, const char* source, const std::function<Reply()>& create) {
    // Shown at once and replaced by the result: extraction may take seconds (NFR-01).
    const std::int64_t progress = tg_.sendMessage(u.chat_id, Catalog::instance().render("processing"));
    Answer answer;
    try {
        const Reply reply = withUser(u, create);
        LOG_INFO << "bot: " << source << " from tg_id=" << u.tg_id << " -> " << reply.status << " " << reply.code;
        answer = describeDraftReply(reply);
    } catch (const telegram::TelegramError& e) {
        LOG_ERROR << "bot: " << source << " from tg_id=" << u.tg_id << ": telegram: " << e.what();
        answer.text = Catalog::instance().render("processing_failed");
    } catch (const backend::BackendUnavailable& e) {
        LOG_ERROR << "bot: " << source << " from tg_id=" << u.tg_id << ": backend unavailable: " << e.what();
        answer.text = Catalog::instance().render("internal_error");
    }
    tg_.editMessageText(u.chat_id, progress, answer.text, answer.keyboard);
}

}  // namespace vdaily::tgbot::bot
