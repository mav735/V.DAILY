#include "telegram/Update.h"

namespace vdaily::tgbot::telegram {

namespace {

std::optional<std::string> stringOrNone(const Json::Value& obj, const char* key) {
    if (!obj[key].isString()) return std::nullopt;
    return obj[key].asString();
}

void readSender(const Json::Value& from, Update& u) {
    u.tg_id = from["id"].asInt64();
    u.username = stringOrNone(from, "username");
    u.first_name = stringOrNone(from, "first_name");
    u.language_code = stringOrNone(from, "language_code");
}

// "/start@vdaily_bot payload" -> ("start", "payload"). False when not a command.
bool splitCommand(const std::string& text, std::string& name, std::string& arg) {
    if (text.size() < 2 || text[0] != '/') return false;
    const std::size_t space = text.find_first_of(" \n");
    std::string head = text.substr(1, space == std::string::npos ? std::string::npos : space - 1);
    if (const std::size_t at = head.find('@'); at != std::string::npos) head.resize(at);
    if (head.empty()) return false;
    name = head;
    if (space != std::string::npos) {
        const std::size_t start = text.find_first_not_of(" \n", space);
        if (start != std::string::npos) arg = text.substr(start);
    }
    return true;
}

}  // namespace

Update parseUpdate(const Json::Value& raw) {
    Update u;
    u.update_id = raw["update_id"].asInt64();

    if (raw.isMember("callback_query")) {
        const Json::Value& cq = raw["callback_query"];
        const Json::Value& msg = cq["message"];
        if (msg["chat"]["type"].asString() != "private") return u;
        u.kind = Update::Kind::Callback;
        readSender(cq["from"], u);
        u.chat_id = msg["chat"]["id"].asInt64();
        u.message_id = msg["message_id"].asInt64();
        u.callback_id = cq["id"].asString();
        u.callback_data = cq["data"].asString();
        return u;
    }

    // Edited messages, channel posts and the rest stay Ignored.
    if (!raw.isMember("message")) return u;
    const Json::Value& msg = raw["message"];
    // Other bots never get an answer: nothing to save, and no reply loops.
    if (msg["chat"]["type"].asString() != "private" || !msg["from"].isObject() || msg["from"]["is_bot"].asBool()) {
        return u;
    }
    readSender(msg["from"], u);
    u.chat_id = msg["chat"]["id"].asInt64();
    u.message_id = msg["message_id"].asInt64();

    if (msg["text"].isString()) {
        u.text = msg["text"].asString();
        u.kind = splitCommand(u.text, u.command, u.command_arg) ? Update::Kind::Command : Update::Kind::Text;
        return u;
    }
    if (msg["voice"].isObject()) {
        const Json::Value& voice = msg["voice"];
        u.kind = Update::Kind::Voice;
        u.file_id = voice["file_id"].asString();
        u.duration_sec = voice["duration"].asInt();
        u.file_size = voice["file_size"].asInt64();
        return u;
    }
    // Photos, stickers, documents, video notes, locations...
    u.kind = Update::Kind::Unsupported;
    return u;
}

}  // namespace vdaily::tgbot::telegram
