#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "backend/BackendApi.h"
#include "telegram/TelegramApi.h"
#include "telegram/Update.h"

namespace vdaily::tgbot::bot {

struct Settings {
    // HTTPS address of the Mini App; empty hides the "Открыть V.DAILY" button.
    std::string miniapp_url;
    // Larger voice files are refused before download.
    std::int64_t max_voice_bytes{1'500'000};
};

// The dialog: /start (FR-01), Mini App button (FR-20), timezone choice
// (FR-25), text (FR-02) and voice (FR-03) messages handed to the backend.
// Holds no state between updates; everything durable lives in the backend.
class Bot {
   public:
    Bot(telegram::TelegramApi& tg, backend::BackendApi& backend, Settings settings);

    // Handles one update. Backend and Telegram failures are reported to the
    // user where possible and never escape.
    void handle(const telegram::Update& update);

   private:
    void onStart(const telegram::Update& u);
    void onHelp(const telegram::Update& u);
    void askTimezone(std::int64_t chat_id);
    void onCallback(const telegram::Update& u);
    void onText(const telegram::Update& u);
    void onVoice(const telegram::Update& u);
    // Shows "processing", runs `create` and replaces the note with the result.
    void processDraft(const telegram::Update& u, const char* source, const std::function<backend::Reply()>& create);

    // Runs `call`; when the backend does not know the user yet (no /start,
    // or the database was reset), registers them and runs it once more.
    backend::Reply withUser(const telegram::Update& u, const std::function<backend::Reply()>& call);
    backend::Profile profileOf(const telegram::Update& u) const;
    telegram::Keyboard appKeyboard() const;
    telegram::Keyboard timezoneKeyboard() const;

    telegram::TelegramApi& tg_;
    backend::BackendApi& backend_;
    Settings settings_;
};

// The user-facing text for an answer of POST /v1/internal/drafts[/voice].
std::string describeDraftReply(const backend::Reply& reply);

// "500 ₽", "499,90 ₽" from kopecks.
std::string formatRubles(std::int64_t amount_minor);

// "2026-12-16" -> "16.12.2026"; anything else unchanged.
std::string formatDate(const std::string& iso);

}  // namespace vdaily::tgbot::bot
