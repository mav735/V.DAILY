#pragma once

#include <json/json.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace vdaily::tgbot::telegram {

// One inline button: a callback button (callback_data) or a Mini App button
// (web_app_url), never both.
struct Button {
    std::string text;
    std::string callback_data;
    std::string web_app_url;
};
using Keyboard = std::vector<std::vector<Button>>;

// Telegram said no, or could not be reached.
class TelegramError : public std::runtime_error {
   public:
    using std::runtime_error::runtime_error;
};

// The Bot API calls the bot makes. Every call is blocking and throws
// TelegramError on failure. Implemented over HTTP by BotApiClient and by fakes
// in the unit tests.
class TelegramApi {
   public:
    virtual ~TelegramApi() = default;

    // Long poll; returns raw Update objects.
    virtual std::vector<Json::Value> getUpdates(std::int64_t offset) = 0;

    // Plain text, no parse mode: user input is echoed back verbatim.
    // Returns the new message_id.
    virtual std::int64_t sendMessage(std::int64_t chat_id, const std::string& text, const Keyboard& keyboard = {}) = 0;

    virtual void editMessageText(std::int64_t chat_id, std::int64_t message_id, const std::string& text,
                                 const Keyboard& keyboard = {}) = 0;

    virtual void answerCallbackQuery(const std::string& callback_id, const std::string& text = {}) = 0;

    // getFile + download; returns the file bytes.
    virtual std::string downloadFile(const std::string& file_id) = 0;
};

}  // namespace vdaily::tgbot::telegram
