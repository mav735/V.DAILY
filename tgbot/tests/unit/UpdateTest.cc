#include <drogon/drogon_test.h>

#include <memory>
#include <string>

#include "telegram/Update.h"

using vdaily::tgbot::telegram::parseUpdate;
using vdaily::tgbot::telegram::Update;

namespace {

Json::Value json(const std::string& text) {
    Json::Value root;
    Json::CharReaderBuilder b;
    std::string errs;
    std::unique_ptr<Json::CharReader> r(b.newCharReader());
    r->parse(text.data(), text.data() + text.size(), &root, &errs);
    return root;
}

}  // namespace

DROGON_TEST(start_command_with_bot_suffix_and_payload) {
    const auto u = parseUpdate(json(R"({"update_id":7,"message":{"message_id":1,
        "from":{"id":42,"first_name":"Аня","username":"anya","language_code":"ru"},
        "chat":{"id":42,"type":"private"},"text":"/start@vdaily_bot ref1"}})"));
    CHECK(u.kind == Update::Kind::Command);
    CHECK(u.update_id == 7);
    CHECK(u.command == "start");
    CHECK(u.command_arg == "ref1");
    CHECK(u.tg_id == 42);
    CHECK(u.chat_id == 42);
    CHECK(u.first_name.value_or("") == "Аня");
    CHECK(u.username.value_or("") == "anya");
}

DROGON_TEST(plain_text_and_voice) {
    const auto text = parseUpdate(json(R"({"update_id":1,"message":{"message_id":2,"from":{"id":5},
        "chat":{"id":5,"type":"private"},"text":"потратил 500 на такси"}})"));
    CHECK(text.kind == Update::Kind::Text);
    CHECK(text.text == "потратил 500 на такси");
    CHECK(!text.username.has_value());

    const auto voice = parseUpdate(json(R"({"update_id":2,"message":{"message_id":3,"from":{"id":5},
        "chat":{"id":5,"type":"private"},"voice":{"file_id":"F1","duration":12,"file_size":34567}}})"));
    CHECK(voice.kind == Update::Kind::Voice);
    CHECK(voice.file_id == "F1");
    CHECK(voice.duration_sec == 12);
    CHECK(voice.file_size == 34567);
}

DROGON_TEST(callback_query) {
    const auto u = parseUpdate(json(R"({"update_id":3,"callback_query":{"id":"cb1","data":"tz:Europe/Moscow",
        "from":{"id":5},"message":{"message_id":9,"chat":{"id":5,"type":"private"}}}})"));
    CHECK(u.kind == Update::Kind::Callback);
    CHECK(u.callback_id == "cb1");
    CHECK(u.callback_data == "tz:Europe/Moscow");
    CHECK(u.message_id == 9);
}

DROGON_TEST(groups_edits_and_media) {
    CHECK(parseUpdate(json(R"({"update_id":4,"message":{"message_id":1,"from":{"id":5},
        "chat":{"id":-100,"type":"group"},"text":"hi"}})")).kind == Update::Kind::Ignored);
    CHECK(parseUpdate(json(R"({"update_id":5,"edited_message":{"message_id":1,"from":{"id":5},
        "chat":{"id":5,"type":"private"},"text":"hi"}})")).kind == Update::Kind::Ignored);
    CHECK(parseUpdate(json(R"({"update_id":6,"message":{"message_id":1,"from":{"id":5},
        "chat":{"id":5,"type":"private"},"photo":[{"file_id":"P"}]}})")).kind == Update::Kind::Unsupported);
    CHECK(parseUpdate(json(R"({"update_id":9,"message":{"message_id":1,"from":{"id":5,"is_bot":true},
        "chat":{"id":5,"type":"private"},"text":"hi"}})")).kind == Update::Kind::Ignored);
    // A lone "/" is text, not a command.
    CHECK(parseUpdate(json(R"({"update_id":8,"message":{"message_id":1,"from":{"id":5},
        "chat":{"id":5,"type":"private"},"text":"/"}})")).kind == Update::Kind::Text);
}
