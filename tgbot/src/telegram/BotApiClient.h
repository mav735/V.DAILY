#pragma once

#include <drogon/HttpClient.h>

#include <string>

#include "telegram/TelegramApi.h"

namespace vdaily::tgbot::telegram {

// TelegramApi over HTTPS with Drogon's HttpClient. Blocking calls: use it only
// from the bot's own threads, never from a Drogon event loop.
//
// The token is part of every URL path, so paths are never logged.
class BotApiClient : public TelegramApi {
   public:
    // api_url: "https://api.telegram.org" (tests point it at a fake).
    BotApiClient(const std::string& api_url, std::string token, int long_poll_seconds);

    std::vector<Json::Value> getUpdates(std::int64_t offset) override;
    std::int64_t sendMessage(std::int64_t chat_id, const std::string& text, const Keyboard& keyboard = {}) override;
    void editMessageText(std::int64_t chat_id, std::int64_t message_id, const std::string& text,
                         const Keyboard& keyboard = {}) override;
    void answerCallbackQuery(const std::string& callback_id, const std::string& text = {}) override;
    std::string downloadFile(const std::string& file_id) override;

    // Startup setup, not part of the dialog: the command list and the menu
    // button that opens the Mini App (FR-20).
    void setMyCommands(const Json::Value& commands);
    void setMiniAppMenuButton(const std::string& text, const std::string& url);

   private:
    Json::Value call(const std::string& method, const Json::Value& params, double timeout_sec = 15.0);

    drogon::HttpClientPtr client_;
    std::string token_;
    int long_poll_seconds_;
};

// Telegram's inline_keyboard markup for a Keyboard.
Json::Value toReplyMarkup(const Keyboard& keyboard);

}  // namespace vdaily::tgbot::telegram
