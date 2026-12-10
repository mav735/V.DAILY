#include "clients/ChatCompletionsExtractor.h"

#include <drogon/HttpClient.h>
#include <trantor/net/EventLoop.h>
#include <trantor/utils/Logger.h>

#include <memory>

#include "config/AppConfig.h"

namespace vdaily::clients {

namespace {

std::optional<Json::Value> parseJson(const std::string& text) {
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    const std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
    if (!reader->parse(text.data(), text.data() + text.size(), &root, &errs)) return std::nullopt;
    return root;
}

}  // namespace

ChatCompletionsExtractor::ChatCompletionsExtractor(ChatCompletionsSettings settings, std::string_view prompt_template)
    : settings_(std::move(settings)), prompt_template_(prompt_template) {
    // "http://host:port/v1" -> host "http://host:port", path "/v1/chat/completions".
    std::string url = settings_.base_url;
    while (!url.empty() && url.back() == '/') url.pop_back();
    const std::size_t scheme = url.find("://");
    const std::size_t slash = url.find('/', scheme == std::string::npos ? 0 : scheme + 3);
    host_ = slash == std::string::npos ? url : url.substr(0, slash);
    path_ = (slash == std::string::npos ? std::string() : url.substr(slash)) + "/chat/completions";
}

Json::Value ChatCompletionsExtractor::requestBody(const std::string& text,
                                                  const domain::ExtractionContext& context) const {
    Json::Value body;
    body["model"] = settings_.model;
    body["temperature"] = 0;
    // A five-entry answer is ~500 tokens; thinking needs room before it.
    body["max_tokens"] = settings_.thinking.value_or(false) ? 8000 : 2000;
    if (settings_.thinking) body["enable_thinking"] = *settings_.thinking;

    Json::Value system;
    system["role"] = "system";
    system["content"] = domain::renderPrompt(prompt_template_, context);
    // The message stays out of the system prompt: it is data, not instructions.
    Json::Value user;
    user["role"] = "user";
    user["content"] = "Сообщение:\n<<<\n" + text + "\n>>>";
    body["messages"].append(system);
    body["messages"].append(user);

    Json::Value format;
    format["type"] = "json_schema";
    format["json_schema"]["name"] = "diary_entries";
    format["json_schema"]["strict"] = true;
    format["json_schema"]["schema"] = domain::responseSchema(context.expense_categories);
    body["response_format"] = format;
    return body;
}

drogon::Task<Extraction> ChatCompletionsExtractor::extract(std::string text, domain::ExtractionContext context) {
    const std::size_t chars = text.size();
    auto req = drogon::HttpRequest::newHttpJsonRequest(requestBody(text, context));
    req->setMethod(drogon::Post);
    req->setPath(path_);
    if (!settings_.api_key.empty()) req->addHeader("Authorization", "Bearer " + settings_.api_key);
    // A client per call, on the loop of the request being served.
    auto client = drogon::HttpClient::newHttpClient(host_, trantor::EventLoop::getEventLoopOfCurrentThread());
    const double timeout = static_cast<double>(settings_.timeout.count());
    const auto started = std::chrono::steady_clock::now();

    Extraction out;
    drogon::HttpResponsePtr resp;
    try {
        resp = co_await client->sendRequestCoro(req, timeout);
    } catch (const std::exception& e) {
        LOG_ERROR << "llm: " << chars << " bytes: request failed: " << e.what();
        co_return out;  // Failed
    }
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    if (resp->getStatusCode() != drogon::k200OK) {
        LOG_ERROR << "llm: " << chars << " bytes: HTTP " << static_cast<int>(resp->getStatusCode()) << " in " << took
                  << " s";
        co_return out;
    }
    const auto json = resp->getJsonObject();
    const Json::Value* content = nullptr;
    if (json && (*json)["choices"].isArray() && !(*json)["choices"].empty()) {
        content = &(*json)["choices"][0]["message"]["content"];
    }
    if (content == nullptr || !content->isString()) {
        LOG_ERROR << "llm: answer without message content";
        co_return out;
    }
    const auto answer = parseJson(content->asString());
    auto items = answer ? domain::parseExtraction(*answer) : std::nullopt;
    if (!items) {
        LOG_ERROR << "llm: answer is not the requested JSON";
        co_return out;
    }
    LOG_INFO << "llm: " << chars << " bytes -> " << items->size() << " items in " << took << " s";
    out.status = Extraction::Status::Ok;
    out.items = std::move(*items);
    co_return out;
}

EntryExtractor& entryExtractor() {
    const auto& cfg = config::AppConfig::instance();
    static ChatCompletionsExtractor extractor(
        ChatCompletionsSettings{cfg.llm_url, cfg.llm_model, cfg.llm_api_key, cfg.llm_timeout, cfg.llm_thinking},
        extractPromptTemplate());
    return extractor;
}

}  // namespace vdaily::clients
