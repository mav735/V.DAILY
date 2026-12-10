#include <drogon/drogon_test.h>

#include <deque>
#include <string>
#include <vector>

#include "bot/Bot.h"
#include "resources/Catalog.h"

using namespace vdaily::tgbot;
using backend::Reply;
using telegram::Update;

namespace {

struct Sent {
    std::string method;
    std::int64_t chat_id{0};
    std::int64_t message_id{0};
    std::string text;
    telegram::Keyboard keyboard;
};

class FakeTelegram : public telegram::TelegramApi {
   public:
    std::vector<Sent> sent;
    std::string file = "OGG";
    bool fail_download = false;

    std::vector<Json::Value> getUpdates(std::int64_t) override { return {}; }
    std::int64_t sendMessage(std::int64_t chat, const std::string& text, const telegram::Keyboard& kb) override {
        sent.push_back({"sendMessage", chat, 0, text, kb});
        return 100 + static_cast<std::int64_t>(sent.size());
    }
    void editMessageText(std::int64_t chat, std::int64_t id, const std::string& text,
                         const telegram::Keyboard& kb) override {
        sent.push_back({"editMessageText", chat, id, text, kb});
    }
    void answerCallbackQuery(const std::string&, const std::string& text) override {
        sent.push_back({"answerCallbackQuery", 0, 0, text, {}});
    }
    std::string downloadFile(const std::string&) override {
        if (fail_download) throw telegram::TelegramError("boom");
        return file;
    }
};

class FakeBackend : public backend::BackendApi {
   public:
    std::vector<std::string> calls;
    std::deque<Reply> replies;  // next answers; default 200 {}
    std::string last_text;
    std::string last_voice;
    std::string last_timezone;

    Reply next() {
        if (replies.empty()) return Reply{200, "", Json::Value(Json::objectValue)};
        Reply r = replies.front();
        replies.pop_front();
        return r;
    }
    Reply startUser(const backend::Profile&) override {
        calls.push_back("start");
        return next();
    }
    Reply setTimezone(std::int64_t, const std::string& tz) override {
        calls.push_back("timezone");
        last_timezone = tz;
        return next();
    }
    Reply createTextDraft(std::int64_t, const std::string& text) override {
        calls.push_back("text");
        last_text = text;
        return next();
    }
    Reply createVoiceDraft(std::int64_t, int, const std::string& ogg) override {
        calls.push_back("voice");
        last_voice = ogg;
        return next();
    }
};

Update command(const std::string& name) {
    Update u;
    u.kind = Update::Kind::Command;
    u.command = name;
    u.tg_id = 42;
    u.chat_id = 42;
    u.first_name = "Аня";
    return u;
}

Update text(const std::string& body) {
    Update u = command("");
    u.kind = Update::Kind::Text;
    u.text = body;
    return u;
}

Reply user(const char* timezone, int status = 200) {
    Json::Value body;
    body["tg_id"] = 42;
    body["timezone"] = timezone ? Json::Value(timezone) : Json::Value(Json::nullValue);
    return Reply{status, "", body};
}

Reply error(int status, const char* code) {
    Json::Value body;
    body["code"] = code;
    return Reply{status, code, body};
}

std::string msg(std::string_view key) { return resources::Catalog::instance().render(key); }

}  // namespace

DROGON_TEST(start_greets_offers_app_and_asks_timezone_once) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {"https://app.example", 1'500'000});

    be.replies.push_back(user(nullptr, 201));
    b.handle(command("start"));
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].text.find("Привет, Аня!") == 0);  // FR-01
    REQUIRE(tg.sent[0].keyboard.size() == 1);
    CHECK(tg.sent[0].keyboard[0][0].web_app_url == "https://app.example");  // FR-20
    CHECK(tg.sent[1].text == msg("ask_timezone"));  // FR-25
    CHECK(tg.sent[1].keyboard[0][0].callback_data.rfind("tz:", 0) == 0);

    tg.sent.clear();
    be.replies.push_back(user("Europe/Moscow"));
    b.handle(command("start"));
    CHECK(tg.sent.size() == 1);  // timezone known: no question
}

DROGON_TEST(start_without_miniapp_url_has_no_button) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {"", 1'500'000});
    be.replies.push_back(user("Europe/Moscow"));
    b.handle(command("start"));
    REQUIRE(tg.sent.size() == 1);
    CHECK(tg.sent[0].keyboard.empty());
}

DROGON_TEST(timezone_button_saves_and_edits_the_prompt) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    Update cb = command("");
    cb.kind = Update::Kind::Callback;
    cb.callback_id = "cb";
    cb.callback_data = "tz:Asia/Yekaterinburg";
    cb.message_id = 77;
    be.replies.push_back(user("Asia/Yekaterinburg"));
    b.handle(cb);
    CHECK(be.last_timezone == "Asia/Yekaterinburg");
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].method == "answerCallbackQuery");
    CHECK(tg.sent[1].method == "editMessageText");
    CHECK(tg.sent[1].message_id == 77);
    CHECK(tg.sent[1].text.find("Екатеринбург") != std::string::npos);
}

DROGON_TEST(foreign_timezone_callback_is_not_sent_to_backend) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    Update cb = command("");
    cb.kind = Update::Kind::Callback;
    cb.callback_id = "cb";
    cb.callback_data = "tz:Mars/Olympus";
    b.handle(cb);
    CHECK(be.calls.empty());
    REQUIRE(tg.sent.size() == 1);
    CHECK(tg.sent[0].method == "answerCallbackQuery");
}

DROGON_TEST(text_shows_progress_then_result) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    be.replies.push_back(error(501, "NOT_IMPLEMENTED"));
    b.handle(text("потратил 500 на такси"));
    CHECK(be.last_text == "потратил 500 на такси");
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].text == msg("processing"));
    CHECK(tg.sent[1].method == "editMessageText");
    CHECK(tg.sent[1].message_id == 101);
    CHECK(tg.sent[1].text == msg("not_ready"));
}

DROGON_TEST(unknown_user_is_registered_and_retried) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    be.replies.push_back(error(404, "USER_NOT_FOUND"));
    be.replies.push_back(user(nullptr, 201));
    be.replies.push_back(error(422, "MESSAGE_TOO_LONG"));
    b.handle(text("..."));
    CHECK((be.calls == std::vector<std::string>{"text", "start", "text"}));
    CHECK(tg.sent.back().text.find("1000") != std::string::npos);  // FR-27
}

DROGON_TEST(voice_is_downloaded_and_forwarded) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {"", 1000});
    Update v = command("");
    v.kind = Update::Kind::Voice;
    v.file_id = "F";
    v.duration_sec = 5;
    v.file_size = 900;
    be.replies.push_back(error(502, "SPEECH_NOT_RECOGNIZED"));
    b.handle(v);
    CHECK(be.last_voice == "OGG");
    CHECK(tg.sent.back().text == msg("speech_not_recognized"));  // FR-26

    tg.sent.clear();
    v.file_size = 1001;
    b.handle(v);
    REQUIRE(tg.sent.size() == 1);
    CHECK(tg.sent[0].text == msg("voice_too_big"));

    tg.sent.clear();
    v.file_size = 10;
    tg.fail_download = true;
    b.handle(v);
    CHECK(tg.sent.back().method == "editMessageText");
    CHECK(tg.sent.back().text == msg("processing_failed"));
}

DROGON_TEST(draft_reply_texts) {
    using bot::describeDraftReply;
    CHECK(describeDraftReply(error(422, "EMPTY_MESSAGE")) == msg("empty_message"));
    CHECK(describeDraftReply(error(429, "RATE_LIMITED")) == msg("rate_limited"));
    CHECK(describeDraftReply(error(502, "PROCESSING_FAILED")) == msg("processing_failed"));
    CHECK(describeDraftReply(error(500, "INTERNAL_ERROR")) == msg("internal_error"));
    CHECK(describeDraftReply(error(422, "VOICE_TOO_LONG")) == msg("voice_too_big"));
    CHECK(describeDraftReply(error(422, "SPEECH_NOT_RECOGNIZED")) == msg("speech_not_recognized"));
    CHECK(describeDraftReply(error(422, "TRANSCRIPT_TOO_LONG")).find("1000") != std::string::npos);
    CHECK(describeDraftReply(error(502, "STT_FAILED")) == msg("processing_failed"));

    Json::Value heard;
    heard["status"] = "received";
    heard["source"] = "voice";
    heard["transcript"] = "Потратил 500 рублей на такси.";
    heard["items"] = Json::Value(Json::arrayValue);
    CHECK(describeDraftReply(Reply{201, "", heard}).find("«Потратил 500 рублей на такси.»") != std::string::npos);

    Json::Value draft;
    draft["status"] = "proposed";
    Json::Value item;
    item["category"] = "finance";
    item["fields"]["amount_minor"] = 50000;
    item["fields"]["description"] = "такси";
    draft["items"].append(item);
    item = Json::Value();
    item["category"] = "task";
    item["fields"]["text"] = "Оплатить интернет";
    draft["items"].append(item);
    const std::string out = describeDraftReply(Reply{201, "", draft});
    CHECK(out.find("• Финансы: 500 ₽ такси") != std::string::npos);
    CHECK(out.find("• Задачи: Оплатить интернет") != std::string::npos);

    draft = Json::Value();
    draft["status"] = "clarifying";
    draft["question"]["text"] = "Сколько потратили?";
    CHECK(describeDraftReply(Reply{201, "", draft}) == "Сколько потратили?");
}

DROGON_TEST(rubles_format) {
    CHECK(bot::formatRubles(50000) == "500 ₽");
    CHECK(bot::formatRubles(49990) == "499,90 ₽");
    CHECK(bot::formatRubles(1005) == "10,05 ₽");
}

DROGON_TEST(every_message_key_used_by_the_bot_exists) {
    for (const char* key : {"welcome", "welcome_no_app", "help", "open_app_button", "ask_timezone", "timezone_saved",
                            "timezone_saved_toast", "processing", "message_too_long", "transcript_too_long",
                            "empty_message", "speech_not_recognized", "processing_failed", "not_ready",
                            "voice_too_big", "rate_limited", "unsupported", "internal_error", "draft_proposed", "voice_transcribed",
                            "category_calendar", "category_finance", "category_food", "category_task",
                            "category_journal"}) {
        CHECK(!msg(key).empty());
    }
    CHECK(resources::Catalog::instance().timezones().size() == 12);
}
