#include "clients/HttpSpeechToText.h"

#include <drogon/HttpClient.h>
#include <trantor/net/EventLoop.h>
#include <trantor/utils/Logger.h>

#include "config/AppConfig.h"

namespace vdaily::clients {

HttpSpeechToText::HttpSpeechToText(std::string base_url, std::chrono::seconds timeout)
    : base_url_(std::move(base_url)), timeout_(timeout) {}

drogon::Task<Transcription> HttpSpeechToText::transcribe(std::string audio) {
    // A client per call, on the loop of the request being served.
    auto client = drogon::HttpClient::newHttpClient(base_url_, trantor::EventLoop::getEventLoopOfCurrentThread());
    auto req = drogon::HttpRequest::newHttpRequest();
    req->setMethod(drogon::Post);
    req->setPath("/v1/transcribe");
    req->setContentTypeString("application/octet-stream");
    const std::size_t bytes = audio.size();
    req->setBody(std::move(audio));
    const double timeout = static_cast<double>(timeout_.count());

    Transcription out;
    drogon::HttpResponsePtr resp;
    try {
        resp = co_await client->sendRequestCoro(req, timeout);
    } catch (const std::exception& e) {
        LOG_ERROR << "stt: " << bytes << " bytes: request failed: " << e.what();
        co_return out;  // Failed
    }
    switch (resp->getStatusCode()) {
        case drogon::k200OK: {
            const auto json = resp->getJsonObject();
            if (!json || !(*json)["text"].isString()) {
                LOG_ERROR << "stt: 200 without a text field";
                co_return out;
            }
            out.status = Transcription::Status::Ok;
            out.text = (*json)["text"].asString();
            out.duration_sec = (*json)["duration_sec"].isNumeric() ? (*json)["duration_sec"].asDouble() : 0.0;
            co_return out;
        }
        case drogon::k400BadRequest:
            out.status = Transcription::Status::BadAudio;
            co_return out;
        case drogon::k413RequestEntityTooLarge:
            out.status = Transcription::Status::TooLong;
            co_return out;
        default:
            LOG_ERROR << "stt: " << bytes << " bytes: HTTP " << static_cast<int>(resp->getStatusCode());
            co_return out;
    }
}

SpeechToText& speechToText() {
    static HttpSpeechToText stt(config::AppConfig::instance().stt_url, config::AppConfig::instance().stt_timeout);
    return stt;
}

}  // namespace vdaily::clients
