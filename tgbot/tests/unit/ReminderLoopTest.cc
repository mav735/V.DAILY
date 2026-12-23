#include <drogon/drogon_test.h>

#include <algorithm>
#include <string>
#include <vector>

#include "Fakes.h"
#include "ReminderLoop.h"

using namespace vdaily::tgbot;
using backend::Reply;
using vdaily::tgbot::testing::FakeBackend;
using vdaily::tgbot::testing::FakeTelegram;

namespace {

Json::Value reminder(const char* id, std::int64_t tg_id, const char* title, int days_until = 0) {
    Json::Value r;
    r["id"] = id;
    r["tg_id"] = Json::Int64(tg_id);
    r["title"] = title;
    r["event_date"] = "2026-12-24";
    r["event_time"] = "15:00";
    r["days_until"] = days_until;
    return r;
}

Reply due(const std::vector<Json::Value>& items) {
    Reply reply{200, "", Json::Value(Json::objectValue)};
    reply.body["items"] = Json::Value(Json::arrayValue);
    for (const auto& item : items) reply.body["items"].append(item);
    return reply;
}

long acks(const FakeBackend& be, const std::string& id) {
    return std::count(be.calls.begin(), be.calls.end(), "sent:" + id);
}

}  // namespace

// FR-14: the reminder goes to its owner's chat, then the backend is told.
DROGON_TEST(due_reminders_are_sent_then_acknowledged) {
    FakeTelegram tg;
    FakeBackend be;
    ReminderLoop loop(tg, be, 15);
    be.replies.push_back(due({reminder("r1", 42, "Встреча с Андреем"), reminder("r2", 43, "Поезд", 1)}));
    loop.sendDue();
    REQUIRE(tg.sent.size() == 2);
    CHECK(tg.sent[0].chat_id == 42);
    CHECK(tg.sent[0].text == "Напоминаю: Встреча с Андреем\nСегодня в 15:00");
    CHECK(tg.sent[1].chat_id == 43);
    CHECK(tg.sent[1].text == "Напоминаю: Поезд\nЗавтра в 15:00");
    CHECK((be.calls == std::vector<std::string>{"due", "sent:r1", "sent:r2"}));
}

DROGON_TEST(a_reminder_days_ahead_names_the_date) {
    FakeTelegram tg;
    FakeBackend be;
    ReminderLoop loop(tg, be, 15);
    be.replies.push_back(due({reminder("r1", 42, "Экзамен", 3)}));
    loop.sendDue();
    REQUIRE(tg.sent.size() == 1);
    CHECK(tg.sent[0].text == "Напоминаю: Экзамен\n24.12.2026 в 15:00");
}

// A user who blocked the bot must not hold back the others, and the failed
// reminder is not acknowledged: the backend offers it again later.
DROGON_TEST(a_failed_send_is_not_acknowledged_and_the_rest_go_on) {
    FakeTelegram tg;
    FakeBackend be;
    ReminderLoop loop(tg, be, 15);
    tg.unreachable = {42};
    be.replies.push_back(due({reminder("r1", 42, "Встреча"), reminder("r2", 43, "Поезд")}));
    loop.sendDue();
    REQUIRE(tg.sent.size() == 1);
    CHECK(tg.sent[0].chat_id == 43);
    CHECK(acks(be, "r1") == 0);
    CHECK(acks(be, "r2") == 1);

    tg.unreachable.clear();
    be.replies.push_back(due({reminder("r1", 42, "Встреча")}));
    loop.sendDue();
    CHECK(tg.sent.size() == 2);
    CHECK(acks(be, "r1") == 1);
}

// Delivered, but the acknowledgement was lost: when the backend offers it
// again, only the acknowledgement is repeated, not the message.
DROGON_TEST(a_lost_acknowledgement_does_not_repeat_the_message) {
    FakeTelegram tg;
    FakeBackend be;
    ReminderLoop loop(tg, be, 15);
    be.down = true;
    be.replies.push_back(due({reminder("r1", 42, "Встреча"), reminder("r2", 43, "Поезд")}));
    loop.sendDue();
    CHECK(tg.sent.size() == 2);  // the second one is still delivered

    be.down = false;
    be.replies.push_back(due({reminder("r1", 42, "Встреча")}));
    loop.sendDue();
    CHECK(tg.sent.size() == 2);
    CHECK(acks(be, "r1") == 1);
}

// More than one batch is due (everyone's 9:00): no waiting for the next poll.
DROGON_TEST(a_full_batch_is_followed_by_the_next_one) {
    FakeTelegram tg;
    FakeBackend be;
    ReminderLoop loop(tg, be, 15);
    std::vector<Json::Value> full;
    for (int i = 0; i < ReminderLoop::kBatch; ++i) full.push_back(reminder(("r" + std::to_string(i)).c_str(), 42, "Планёрка"));
    be.replies.push_back(due(full));
    for (int i = 0; i < ReminderLoop::kBatch; ++i) be.replies.push_back(Reply{204, "", {}});
    be.replies.push_back(due({reminder("last", 43, "Планёрка")}));
    loop.sendDue();
    CHECK(tg.sent.size() == static_cast<std::size_t>(ReminderLoop::kBatch) + 1);
    CHECK(tg.sent.back().chat_id == 43);
    CHECK(std::count(be.calls.begin(), be.calls.end(), "due") == 2);
}

DROGON_TEST(a_backend_error_sends_nothing) {
    FakeTelegram tg;
    FakeBackend be;
    ReminderLoop loop(tg, be, 15);
    be.replies.push_back(Reply{500, "INTERNAL_ERROR", Json::Value(Json::objectValue)});
    loop.sendDue();
    CHECK(tg.sent.empty());
    CHECK((be.calls == std::vector<std::string>{"due"}));
}
