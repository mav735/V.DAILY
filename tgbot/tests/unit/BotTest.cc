#include <drogon/drogon_test.h>

#include <string>
#include <vector>

#include "Fakes.h"
#include "bot/Bot.h"
#include "resources/Catalog.h"

using namespace vdaily::tgbot;
using backend::Reply;
using telegram::Update;
using vdaily::tgbot::testing::FakeBackend;
using vdaily::tgbot::testing::FakeTelegram;

namespace {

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

constexpr const char* kDraftId = "0b6a4d1e-1f6e-4c3b-9a55-6f0f2a1c9e01";

// A draft as the backend returns it: one taxi expense.
Json::Value draftJson(const char* status, const char* question_field = nullptr) {
    Json::Value d;
    d["id"] = kDraftId;
    d["status"] = status;
    d["source"] = "text";
    d["transcript"] = Json::Value(Json::nullValue);
    d["question"] = Json::Value(Json::nullValue);
    if (question_field) {
        d["question"]["item_id"] = Json::Value(Json::nullValue);
        d["question"]["field"] = question_field;
        d["question"]["text"] = Json::Value(Json::nullValue);
    }
    Json::Value item;
    item["category"] = "finance";
    item["fields"]["amount_minor"] = 50000;
    item["fields"]["description"] = "такси";
    d["items"].append(item);
    return d;
}

Update button(const std::string& data) {
    Update cb = command("");
    cb.kind = Update::Kind::Callback;
    cb.callback_id = "cb";
    cb.callback_data = data;
    cb.message_id = 77;
    return cb;
}

std::vector<std::string> buttonData(const telegram::Keyboard& kb) {
    std::vector<std::string> out;
    for (const auto& row : kb) {
        for (const auto& b : row) out.push_back(b.callback_data);
    }
    return out;
}

std::string save() { return bot::draftButtonData('s', kDraftId); }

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
    be.replies.push_back(Reply{201, "", draftJson("proposed")});
    b.handle(text("потратил 500 на такси"));
    CHECK(be.last_text == "потратил 500 на такси");
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].text == msg("processing"));
    CHECK(tg.sent[1].method == "editMessageText");
    CHECK(tg.sent[1].message_id == 101);
    CHECK(tg.sent[1].text.find("• Финансы: 500 ₽ такси") != std::string::npos);
    // FR-06..FR-09: the card carries its buttons.
    CHECK(buttonData(tg.sent[1].keyboard).size() == 3);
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
    CHECK(describeDraftReply(error(422, "EMPTY_MESSAGE")).text == msg("empty_message"));
    CHECK(describeDraftReply(error(429, "RATE_LIMITED")).text == msg("rate_limited"));
    CHECK(describeDraftReply(error(502, "PROCESSING_FAILED")).text == msg("processing_failed"));
    CHECK(describeDraftReply(error(500, "INTERNAL_ERROR")).text == msg("internal_error"));
    CHECK(describeDraftReply(error(422, "VOICE_TOO_LONG")).text == msg("voice_too_big"));
    CHECK(describeDraftReply(error(422, "SPEECH_NOT_RECOGNIZED")).text == msg("speech_not_recognized"));
    CHECK(describeDraftReply(error(422, "TRANSCRIPT_TOO_LONG")).text.find("1000") != std::string::npos);
    CHECK(describeDraftReply(error(502, "STT_FAILED")).text == msg("processing_failed"));

    Json::Value draft;
    draft["status"] = "proposed";
    draft["source"] = "text";
    draft["transcript"] = Json::Value(Json::nullValue);
    Json::Value item;
    item["category"] = "finance";
    item["fields"]["amount_minor"] = 50000;
    item["fields"]["description"] = "такси";
    draft["items"].append(item);
    item = Json::Value();
    item["category"] = "task";
    item["fields"]["text"] = "Оплатить интернет";
    item["fields"]["due_date"] = "2026-12-11";
    draft["items"].append(item);
    item = Json::Value();
    item["category"] = "calendar";
    item["fields"]["title"] = "Встреча с Андреем";
    item["fields"]["date"] = "2026-12-11";
    item["fields"]["time"] = "15:00";
    draft["items"].append(item);
    item = Json::Value();
    item["category"] = "food";
    item["fields"]["description"] = "Борщ, хлеб";
    item["fields"]["kcal"] = 380.0;
    draft["items"].append(item);
    draft["id"] = kDraftId;
    std::string out = describeDraftReply(Reply{201, "", draft}).text;
    CHECK(out.rfind(msg("draft_proposed").substr(0, 10), 0) == 0);
    CHECK(out.find("• Финансы: 500 ₽ такси") != std::string::npos);
    CHECK(out.find("• Задачи: Оплатить интернет, до 11.12.2026") != std::string::npos);
    CHECK(out.find("• Календарь: Встреча с Андреем, 11.12.2026 15:00") != std::string::npos);
    CHECK(out.find("• Питание: Борщ, хлеб, ≈380 ккал") != std::string::npos);

    // Voice: what was heard comes first.
    draft["source"] = "voice";
    draft["transcript"] = "Потратил 500 рублей на такси.";
    out = describeDraftReply(Reply{201, "", draft}).text;
    CHECK(out.rfind("Распознал: «Потратил 500 рублей на такси.»\n\n", 0) == 0);

    // FR-10: the list, then the question; the model's wording wins.
    draft["status"] = "clarifying";
    draft["question"]["field"] = "amount_minor";
    draft["question"]["text"] = "На какую сумму был подарок?";
    out = describeDraftReply(Reply{201, "", draft}).text;
    CHECK(out.find("• Финансы: 500 ₽ такси") != std::string::npos);
    CHECK(out.find("\n\nНа какую сумму был подарок?") != std::string::npos);
    draft["question"]["text"] = Json::Value(Json::nullValue);
    CHECK(describeDraftReply(Reply{201, "", draft}).text.find(msg("ask_amount_minor")) != std::string::npos);
    draft["question"]["field"] = "something_new";
    CHECK(describeDraftReply(Reply{201, "", draft}).text.find(msg("ask_details")) != std::string::npos);

    // Nothing to record: say so, with the transcript for voice.
    CHECK(describeDraftReply(error(422, "NOTHING_TO_SAVE")).text == msg("nothing_found"));
    Reply nothing = error(422, "NOTHING_TO_SAVE");
    nothing.body["transcript"] = "Ну это самое";
    CHECK(describeDraftReply(nothing).text == "Распознал: «Ну это самое»\n\n" + msg("nothing_found"));
    CHECK(describeDraftReply(error(502, "EXTRACTION_FAILED")).text == msg("processing_failed"));
}

// FR-14: the user sees the reminder before saving, and that there is none.
DROGON_TEST(card_shows_the_reminder) {
    Json::Value draft = draftJson("proposed");
    Json::Value event;
    event["category"] = "calendar";
    event["fields"]["title"] = "Встреча";
    event["fields"]["date"] = "2026-12-24";
    event["fields"]["time"] = "15:00";
    draft["items"] = Json::Value(Json::arrayValue);
    draft["items"].append(event);
    CHECK(bot::draftCard(draft).text.find("напомню") == std::string::npos);
    draft["items"][0]["fields"]["remind_before_minutes"] = 60;
    CHECK(bot::draftCard(draft).text.find("• Календарь: Встреча, 24.12.2026 15:00, напомню за 1 ч") != std::string::npos);
    CHECK(bot::savedText(draft["items"]).find(", напомню за 1 ч") != std::string::npos);
    draft["items"][0]["fields"]["remind_before_minutes"] = 0;
    CHECK(bot::draftCard(draft).text.find("• Календарь: Встреча, 24.12.2026 15:00, напомню в это время") != std::string::npos);
}

// FR-18: four estimates, and an assumed portion is said to be one.
DROGON_TEST(card_shows_the_nutrition_estimate) {
    Json::Value draft = draftJson("proposed");
    Json::Value meal;
    meal["category"] = "food";
    meal["fields"]["description"] = "Борщ";
    meal["fields"]["kcal"] = 319.6;
    meal["fields"]["protein_g"] = 12.4;
    meal["fields"]["fat_g"] = 15;
    meal["fields"]["carbs_g"] = 30.5;
    meal["fields"]["portion_assumed"] = true;
    draft["items"] = Json::Value(Json::arrayValue);
    draft["items"].append(meal);
    CHECK(bot::draftCard(draft).text.find("• Питание: Борщ, ≈320 ккал (Б 12, Ж 15, У 31), порция примерная") !=
          std::string::npos);
    draft["items"][0]["fields"]["portion_assumed"] = false;
    CHECK(bot::draftCard(draft).text.find("порция") == std::string::npos);
    // No estimate: nothing to assume about.
    for (const char* key : {"kcal", "protein_g", "fat_g", "carbs_g"}) draft["items"][0]["fields"].removeMember(key);
    draft["items"][0]["fields"]["portion_assumed"] = true;
    CHECK(bot::draftCard(draft).text.find("ккал") == std::string::npos);
    CHECK(bot::draftCard(draft).text.find("порция") == std::string::npos);
}

DROGON_TEST(reminder_offsets_format) {
    CHECK(bot::formatMinutes(15) == "15 мин");
    CHECK(bot::formatMinutes(60) == "1 ч");
    CHECK(bot::formatMinutes(90) == "1 ч 30 мин");
    CHECK(bot::formatMinutes(1440) == "1 дн");
    CHECK(bot::formatMinutes(2 * 1440 + 65) == "2 дн 1 ч 5 мин");
}

DROGON_TEST(dates_format) {
    CHECK(bot::formatDate("2026-12-16") == "16.12.2026");
    CHECK(bot::formatDate("завтра") == "завтра");
}

DROGON_TEST(rubles_format) {
    CHECK(bot::formatRubles(50000) == "500 ₽");
    CHECK(bot::formatRubles(49990) == "499,90 ₽");
    CHECK(bot::formatRubles(1005) == "10,05 ₽");
}

DROGON_TEST(every_message_key_used_by_the_bot_exists) {
    for (const char* key : {"welcome", "welcome_no_app", "help", "open_app_button", "ask_timezone", "timezone_saved",
                            "timezone_saved_toast", "processing", "message_too_long", "transcript_too_long",
                            "empty_message", "speech_not_recognized", "processing_failed",
                            "voice_too_big", "rate_limited", "unsupported", "internal_error", "draft_proposed", "voice_heard",
                            "nothing_found", "ask_amount_minor", "ask_category", "ask_date",
                            "ask_title", "ask_description", "ask_text", "ask_details",
                            "category_calendar", "category_finance", "category_food", "category_task",
                            "category_journal", "draft_updated", "draft_saved", "draft_cancelled",
                            "draft_all_removed", "draft_expired", "ask_correction", "timezone_before_save",
                            "button_save", "button_edit", "button_cancel", "button_save_as_is", "toast_saved",
                            "toast_cancelled", "toast_answer_first", "reminder", "reminder_today",
                            "reminder_tomorrow", "reminder_on_date"}) {
        CHECK(!msg(key).empty());
    }
    CHECK(resources::Catalog::instance().timezones().size() == 12);
}

DROGON_TEST(card_buttons_follow_the_status) {
    using bot::draftCard;
    const std::string id = kDraftId;
    // Proposed: save, correct, cancel (FR-07..FR-09).
    auto card = draftCard(draftJson("proposed"));
    CHECK((buttonData(card.keyboard) == std::vector<std::string>{"d:s:" + id, "d:e:" + id, "d:c:" + id}));
    CHECK(card.keyboard[0][0].text == msg("button_save"));
    for (const auto& data : buttonData(card.keyboard)) CHECK(data.size() <= 64);  // Telegram's limit

    // A question: nothing can be saved before the answer (FR-10), only cancelled.
    card = draftCard(draftJson("clarifying", "amount_minor"));
    CHECK((buttonData(card.keyboard) == std::vector<std::string>{"d:c:" + id}));
    CHECK(card.text.find(msg("ask_amount_minor")) != std::string::npos);

    // After «Исправить»: the hint, and saving as is stays possible.
    card = draftCard(draftJson("clarifying", "correction"));
    CHECK((buttonData(card.keyboard) == std::vector<std::string>{"d:s:" + id, "d:c:" + id}));
    CHECK(card.keyboard[0][0].text == msg("button_save_as_is"));
    CHECK(card.text.find(msg("ask_correction")) != std::string::npos);

    // Decided drafts have no buttons.
    card = draftCard(draftJson("saved"));
    CHECK(card.keyboard.empty());
    CHECK(card.text == bot::savedText(draftJson("saved")["items"]));
    CHECK(draftCard(draftJson("cancelled")).text == msg("draft_cancelled"));
    CHECK(draftCard(draftJson("cancelled"), true).text == msg("draft_all_removed"));

    // A follow-up (200) says the entries were updated.
    const auto updated = bot::describeDraftReply(Reply{200, "", draftJson("proposed")});
    CHECK(updated.text.rfind(msg("draft_updated").substr(0, 10), 0) == 0);
    CHECK(buttonData(updated.keyboard).size() == 3);
}

DROGON_TEST(save_button_confirms_and_shows_what_was_saved) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {"https://app.test", 1'500'000});
    Json::Value saved;
    saved["status"] = "saved";
    saved["items"] = draftJson("saved")["items"];
    be.replies.push_back(Reply{200, "", saved});
    b.handle(button(save()));
    CHECK((be.calls == std::vector<std::string>{"confirm"}));
    CHECK(be.last_draft == kDraftId);
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].method == "answerCallbackQuery");
    CHECK(tg.sent[0].text == msg("toast_saved"));
    CHECK(tg.sent[1].method == "editMessageText");
    CHECK(tg.sent[1].message_id == 77);
    CHECK(tg.sent[1].text == bot::savedText(saved["items"]));
    CHECK(tg.sent[1].text.find("• Финансы: 500 ₽ такси") != std::string::npos);
    // The Mini App button: where the saved entries are (FR-11).
    REQUIRE(tg.sent[1].keyboard.size() == 1);
    CHECK(tg.sent[1].keyboard[0][0].web_app_url == "https://app.test");
}

DROGON_TEST(save_without_timezone_asks_it_and_saves_on_the_same_tap) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    be.replies.push_back(error(409, "TIMEZONE_REQUIRED"));
    b.handle(button(save()));
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[1].method == "sendMessage");
    CHECK(tg.sent[1].text == msg("timezone_before_save"));
    const auto zones = buttonData(tg.sent[1].keyboard);
    REQUIRE(zones.size() == 12);
    CHECK(zones[0] == std::string("z:0:") + kDraftId);
    for (const auto& data : zones) CHECK(data.size() <= 64);

    tg.sent.clear();
    be.calls.clear();
    be.replies.push_back(user("Europe/Kaliningrad"));
    Json::Value saved;
    saved["items"] = draftJson("saved")["items"];
    be.replies.push_back(Reply{200, "", saved});
    b.handle(button(zones[0]));
    CHECK((be.calls == std::vector<std::string>{"timezone", "confirm"}));
    CHECK(be.last_timezone == resources::Catalog::instance().timezones()[0].zone);
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[1].text.find("• Финансы: 500 ₽ такси") != std::string::npos);

    // A zone index out of the list is ignored.
    be.calls.clear();
    b.handle(button(std::string("z:99:") + kDraftId));
    CHECK(be.calls.empty());
}

DROGON_TEST(edit_button_waits_for_a_correction) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    be.replies.push_back(Reply{200, "", draftJson("clarifying", "correction")});
    b.handle(button(bot::draftButtonData('e', kDraftId)));
    CHECK((be.calls == std::vector<std::string>{"correct"}));
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[1].text.find(msg("ask_correction")) != std::string::npos);
    CHECK(tg.sent[1].keyboard[0][0].text == msg("button_save_as_is"));
}

DROGON_TEST(cancel_button_drops_the_draft) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    be.replies.push_back(Reply{200, "", draftJson("cancelled")});
    b.handle(button(bot::draftButtonData('c', kDraftId)));
    CHECK((be.calls == std::vector<std::string>{"cancel"}));
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].text == msg("toast_cancelled"));
    CHECK(tg.sent[1].text == msg("draft_cancelled"));
    CHECK(tg.sent[1].keyboard.empty());
}

DROGON_TEST(stale_or_expired_buttons) {
    FakeTelegram tg;
    FakeBackend be;
    bot::Bot b(tg, be, {});
    // Save while a question is open: the card is redrawn with the question.
    be.replies.push_back(error(409, "DRAFT_NOT_EDITABLE"));
    be.replies.push_back(Reply{200, "", draftJson("clarifying", "amount_minor")});
    b.handle(button(save()));
    CHECK((be.calls == std::vector<std::string>{"confirm", "get"}));
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].text == msg("toast_answer_first"));
    CHECK(tg.sent[1].text.find(msg("ask_amount_minor")) != std::string::npos);

    tg.sent.clear();
    be.replies.push_back(error(409, "DRAFT_EXPIRED"));
    b.handle(button(bot::draftButtonData('e', kDraftId)));
    CHECK(tg.sent.back().text == msg("draft_expired"));

    // Malformed data never reaches the backend.
    be.calls.clear();
    tg.sent.clear();
    b.handle(button("d:s:not-a-uuid"));
    b.handle(button(std::string("d:x:") + kDraftId));
    CHECK((be.calls.empty()));
    CHECK(tg.sent.size() == 2);
}
