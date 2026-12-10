#include "bot/Bot.h"

#include <trantor/utils/Logger.h>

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
    } else if (category == "food") {
        summary = f["description"].asString();
        // FR-18: an estimate, and said so.
        if (f["kcal"].isNumeric()) summary += ", ≈" + std::to_string(f["kcal"].asInt()) + " ккал";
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

std::string describeDraftReply(const Reply& reply) {
    const Catalog& c = Catalog::instance();
    if (reply.ok()) {
        const Json::Value& draft = reply.body;
        std::string items;
        for (const auto& item : draft["items"]) items += (items.empty() ? "" : "\n") + itemLine(item);
        std::string out = heardPrefix(draft) + c.render("draft_proposed", {{"items", items}});
        if (draft["status"].asString() == "clarifying" && draft["question"].isObject()) {
            out += "\n\n" + questionText(draft["question"]);
        }
        // Until review buttons exist (I11) the draft cannot be saved from the chat.
        return out + "\n\n" + c.render("review_pending");
    }
    if (reply.code == "NOTHING_TO_SAVE") return heardPrefix(reply.body) + c.render("nothing_found");
    if (reply.code == "MESSAGE_TOO_LONG") return c.render("message_too_long", {{"limit", kMessageLimit}});
    if (reply.code == "TRANSCRIPT_TOO_LONG") return c.render("transcript_too_long", {{"limit", kMessageLimit}});
    if (reply.code == "EMPTY_MESSAGE") return c.render("empty_message");
    if (reply.code == "SPEECH_NOT_RECOGNIZED") return c.render("speech_not_recognized");
    if (reply.code == "VOICE_TOO_LONG") return c.render("voice_too_big");
    switch (reply.status) {
        case 413: return c.render("voice_too_big");
        case 429: return c.render("rate_limited");
        case 501: return c.render("not_ready");
        case 422:
        case 502: return c.render("processing_failed");  // FR-26
        default: return c.render("internal_error");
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

telegram::Keyboard Bot::timezoneKeyboard() const {
    telegram::Keyboard kb;
    for (const auto& tz : Catalog::instance().timezones()) {
        if (kb.empty() || kb.back().size() == 2) kb.emplace_back();
        kb.back().push_back(telegram::Button{tz.label, std::string(kTimezonePrefix) + tz.zone, ""});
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

void Bot::askTimezone(std::int64_t chat_id) {
    tg_.sendMessage(chat_id, Catalog::instance().render("ask_timezone"), timezoneKeyboard());
}

void Bot::onCallback(const Update& u) {
    const std::string& data = u.callback_data;
    if (data.rfind(kTimezonePrefix, 0) != 0) {
        tg_.answerCallbackQuery(u.callback_id);  // stale or foreign button: just stop the spinner
        return;
    }
    const std::string zone = data.substr(kTimezonePrefix.size());
    bool listed = false;
    for (const auto& tz : Catalog::instance().timezones()) listed = listed || tz.zone == zone;
    if (!listed) {
        tg_.answerCallbackQuery(u.callback_id);
        return;
    }
    const Reply reply = withUser(u, [&] { return backend_.setTimezone(u.tg_id, zone); });
    if (!reply.ok()) {
        LOG_ERROR << "bot: set timezone for tg_id=" << u.tg_id << " answered " << reply.status << " " << reply.code;
        tg_.answerCallbackQuery(u.callback_id, Catalog::instance().render("internal_error"));
        return;
    }
    tg_.answerCallbackQuery(u.callback_id, Catalog::instance().render("timezone_saved_toast"));
    tg_.editMessageText(u.chat_id, u.message_id,
                        Catalog::instance().render("timezone_saved", {{"label", Catalog::instance().timezoneLabel(zone)}}));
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
    std::string answer;
    try {
        const Reply reply = withUser(u, create);
        LOG_INFO << "bot: " << source << " from tg_id=" << u.tg_id << " -> " << reply.status << " " << reply.code;
        answer = describeDraftReply(reply);
    } catch (const telegram::TelegramError& e) {
        LOG_ERROR << "bot: " << source << " from tg_id=" << u.tg_id << ": telegram: " << e.what();
        answer = Catalog::instance().render("processing_failed");
    } catch (const backend::BackendUnavailable& e) {
        LOG_ERROR << "bot: " << source << " from tg_id=" << u.tg_id << ": backend unavailable: " << e.what();
        answer = Catalog::instance().render("internal_error");
    }
    tg_.editMessageText(u.chat_id, progress, answer);
}

}  // namespace vdaily::tgbot::bot
