#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "backend/BackendApi.h"
#include "telegram/TelegramApi.h"

// Fakes of Telegram and the backend shared by the bot's unit tests: they
// record what the bot did and answer what the test queued.
namespace vdaily::tgbot::testing {

using backend::Reply;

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
    std::vector<std::int64_t> unreachable;  // chats sendMessage fails for

    std::vector<Json::Value> getUpdates(std::int64_t) override { return {}; }
    std::int64_t sendMessage(std::int64_t chat, const std::string& text, const telegram::Keyboard& kb) override {
        if (std::find(unreachable.begin(), unreachable.end(), chat) != unreachable.end()) {
            throw telegram::TelegramError("sendMessage: 403 Forbidden: bot was blocked by the user");
        }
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
    std::string last_draft;
    Reply draftCall(const char* name, const std::string& id) {
        calls.push_back(name);
        last_draft = id;
        return next();
    }
    Reply getDraft(std::int64_t, const std::string& id) override { return draftCall("get", id); }
    Reply confirmDraft(std::int64_t, const std::string& id) override { return draftCall("confirm", id); }
    Reply correctDraft(std::int64_t, const std::string& id) override { return draftCall("correct", id); }
    Reply cancelDraft(std::int64_t, const std::string& id) override { return draftCall("cancel", id); }
    bool down = false;  // reminderSent cannot reach the backend
    Reply dueReminders(int) override {
        calls.push_back("due");
        return next();
    }
    Reply reminderSent(const std::string& id) override {
        if (down) throw backend::BackendUnavailable("down");
        calls.push_back("sent:" + id);
        return next();
    }
};

}  // namespace vdaily::tgbot::testing
