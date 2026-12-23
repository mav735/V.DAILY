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
// (FR-25), text (FR-02) and voice (FR-03) messages handed to the backend,
// and the card of proposed entries with «Сохранить», «Исправить» and
// «Отменить» (FR-06..FR-09). Holds no state between updates: which draft a
// button means is in its callback data, and whether a message answers an
// open question the backend decides (FR-07, FR-10).
class Bot {
   public:
    Bot(telegram::TelegramApi& tg, backend::BackendApi& backend, Settings settings);

    // Handles one update. Backend and Telegram failures are reported to the
    // user where possible and never escape.
    void handle(const telegram::Update& update);

   private:
    void onStart(const telegram::Update& u);
    void onHelp(const telegram::Update& u);
    // `draft_id` set: the zone is asked to save that draft, which is saved
    // right after the tap.
    void askTimezone(std::int64_t chat_id, const std::string& draft_id = {});
    void onCallback(const telegram::Update& u);
    void onTimezoneButton(const telegram::Update& u, const std::string& zone, const std::string& draft_id);
    void onDraftButton(const telegram::Update& u, const std::string& action, const std::string& draft_id);
    // A button that no longer fits the draft (decided elsewhere, stale card):
    // the card is redrawn as the draft is now.
    void refreshCard(const telegram::Update& u, const std::string& draft_id);
    // Confirms `draft_id`; false when the backend said no (the reply is in `out`).
    bool saveDraft(const telegram::Update& u, const std::string& draft_id, backend::Reply& out);
    void onText(const telegram::Update& u);
    void onVoice(const telegram::Update& u);
    // Shows "processing", runs `create` and replaces the note with the result.
    void processDraft(const telegram::Update& u, const char* source, const std::function<backend::Reply()>& create);

    // Runs `call`; when the backend does not know the user yet (no /start,
    // or the database was reset), registers them and runs it once more.
    backend::Reply withUser(const telegram::Update& u, const std::function<backend::Reply()>& call);
    backend::Profile profileOf(const telegram::Update& u) const;
    telegram::Keyboard appKeyboard() const;
    telegram::Keyboard timezoneKeyboard(const std::string& draft_id = {}) const;

    telegram::TelegramApi& tg_;
    backend::BackendApi& backend_;
    Settings settings_;
};

// A message to show: text and its inline buttons.
struct Answer {
    std::string text;
    telegram::Keyboard keyboard;
};

// The answer to POST /v1/internal/drafts[/voice]: the draft card, or the
// error in words. A 200 is a follow-up that changed an open draft.
Answer describeDraftReply(const backend::Reply& reply);

// The card of a draft (the backend's Draft JSON): its entries, the open
// question and the buttons its status allows. `updated` after a follow-up.
Answer draftCard(const Json::Value& draft, bool updated = false);

// "Сохранил: …" with the items of a confirm answer.
std::string savedText(const Json::Value& items);

// Callback data of a draft button: "d:<action>:<draft id>", within
// Telegram's 64 bytes. Actions: s (save), e (edit), c (cancel).
std::string draftButtonData(char action, const std::string& draft_id);

// "500 ₽", "499,90 ₽" from kopecks.
std::string formatRubles(std::int64_t amount_minor);

// "15 мин", "1 ч 30 мин", "1 дн" from a positive number of minutes.
std::string formatMinutes(int minutes);

// "2026-12-16" -> "16.12.2026"; anything else unchanged.
std::string formatDate(const std::string& iso);

}  // namespace vdaily::tgbot::bot
