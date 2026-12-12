#include "telegram/BotApiClient.h"

#include <drogon/HttpRequest.h>
#include <drogon/HttpResponse.h>

#include <memory>

namespace vdaily::tgbot::telegram {

namespace {

Json::Value parseJson(std::string_view body) {
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    if (!reader->parse(body.data(), body.data() + body.size(), &root, &errs)) {
        throw TelegramError("Telegram answered with invalid JSON");
    }
    return root;
}

}  // namespace

Json::Value toReplyMarkup(const Keyboard& keyboard) {
    Json::Value rows(Json::arrayValue);
    for (const auto& row : keyboard) {
        Json::Value out_row(Json::arrayValue);
        for (const auto& b : row) {
            Json::Value btn;
            btn["text"] = b.text;
            if (!b.web_app_url.empty()) {
                btn["web_app"]["url"] = b.web_app_url;
            } else {
                btn["callback_data"] = b.callback_data;
            }
            out_row.append(btn);
        }
        rows.append(out_row);
    }
    Json::Value markup;
    markup["inline_keyboard"] = rows;
    return markup;
}

BotApiClient::BotApiClient(const std::string& api_url, std::string token, int long_poll_seconds)
    : client_(drogon::HttpClient::newHttpClient(api_url)),
      token_(std::move(token)),
      long_poll_seconds_(long_poll_seconds) {}

Json::Value BotApiClient::call(const std::string& method, const Json::Value& params, double timeout_sec) {
    auto req = drogon::HttpRequest::newHttpJsonRequest(params);
    req->setMethod(drogon::Post);
    req->setPath("/bot" + token_ + "/" + method);
    const auto [result, resp] = client_->sendRequest(req, timeout_sec);
    if (result != drogon::ReqResult::Ok || !resp) {
        throw TelegramError(method + ": transport error " + drogon::to_string(result));
    }
    const Json::Value body = parseJson(resp->getBody());
    if (!body["ok"].asBool()) {
        throw TelegramError(method + ": " + std::to_string(body["error_code"].asInt()) + " " +
                            body["description"].asString());
    }
    return body["result"];
}

std::vector<Json::Value> BotApiClient::getUpdates(std::int64_t offset) {
    Json::Value params;
    params["offset"] = Json::Int64(offset);
    params["timeout"] = long_poll_seconds_;
    params["allowed_updates"].append("message");
    params["allowed_updates"].append("callback_query");
    const Json::Value result = call("getUpdates", params, long_poll_seconds_ + 15.0);
    std::vector<Json::Value> out;
    for (const auto& u : result) out.push_back(u);
    return out;
}

std::int64_t BotApiClient::sendMessage(std::int64_t chat_id, const std::string& text, const Keyboard& keyboard) {
    Json::Value params;
    params["chat_id"] = Json::Int64(chat_id);
    params["text"] = text;
    params["link_preview_options"]["is_disabled"] = true;
    if (!keyboard.empty()) params["reply_markup"] = toReplyMarkup(keyboard);
    return call("sendMessage", params)["message_id"].asInt64();
}

void BotApiClient::editMessageText(std::int64_t chat_id, std::int64_t message_id, const std::string& text,
                                   const Keyboard& keyboard) {
    Json::Value params;
    params["chat_id"] = Json::Int64(chat_id);
    params["message_id"] = Json::Int64(message_id);
    params["text"] = text;
    params["link_preview_options"]["is_disabled"] = true;
    if (!keyboard.empty()) params["reply_markup"] = toReplyMarkup(keyboard);
    call("editMessageText", params);
}

void BotApiClient::answerCallbackQuery(const std::string& callback_id, const std::string& text) {
    Json::Value params;
    params["callback_query_id"] = callback_id;
    if (!text.empty()) params["text"] = text;
    call("answerCallbackQuery", params);
}

std::string BotApiClient::downloadFile(const std::string& file_id) {
    Json::Value params;
    params["file_id"] = file_id;
    const std::string file_path = call("getFile", params)["file_path"].asString();
    if (file_path.empty()) throw TelegramError("getFile: no file_path");

    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Get);
    req->setPath("/file/bot" + token_ + "/" + file_path);
    const auto [result, resp] = client_->sendRequest(req, 30.0);
    if (result != drogon::ReqResult::Ok || !resp) {
        throw TelegramError("file download: transport error " + drogon::to_string(result));
    }
    if (resp->getStatusCode() != drogon::k200OK) {
        throw TelegramError("file download: HTTP " + std::to_string(static_cast<int>(resp->getStatusCode())));
    }
    return std::string(resp->getBody());
}

void BotApiClient::setMyCommands(const Json::Value& commands) {
    Json::Value params;
    params["commands"] = commands;
    call("setMyCommands", params);
}

void BotApiClient::setMiniAppMenuButton(const std::string& text, const std::string& url) {
    Json::Value params;
    params["menu_button"]["type"] = "web_app";
    params["menu_button"]["text"] = text;
    params["menu_button"]["web_app"]["url"] = url;
    call("setChatMenuButton", params);
}

}  // namespace vdaily::tgbot::telegram
