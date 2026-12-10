#pragma once

#include <json/json.h>

#include <cstdint>
#include <optional>
#include <string>

namespace vdaily::tgbot::telegram {

// What a Telegram update means to the bot. Only private chats are handled;
// anything else is Ignored.
struct Update {
    enum class Kind { Ignored, Command, Text, Voice, Callback, Unsupported };

    Kind kind{Kind::Ignored};
    std::int64_t update_id{0};
    std::int64_t chat_id{0};

    // Sender profile, sent to the backend on /start (FR-01).
    std::int64_t tg_id{0};
    std::optional<std::string> username;
    std::optional<std::string> first_name;
    std::optional<std::string> language_code;

    // Command: name without '/' and bot suffix ("start"), and its argument.
    std::string command;
    std::string command_arg;

    // Text message body.
    std::string text;

    // Voice message.
    std::string file_id;
    int duration_sec{0};
    std::int64_t file_size{0};

    // Callback query: id to answer, data, and the message the button is on.
    std::string callback_id;
    std::string callback_data;
    std::int64_t message_id{0};
};

// Reads one element of getUpdates' `result` array.
Update parseUpdate(const Json::Value& raw);

}  // namespace vdaily::tgbot::telegram
