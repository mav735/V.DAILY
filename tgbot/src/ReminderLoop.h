#pragma once

#include <chrono>
#include <set>
#include <stop_token>
#include <string>
#include <thread>

#include "backend/BackendApi.h"
#include "telegram/TelegramApi.h"

namespace vdaily::tgbot {

// Sends due reminders (FR-14) from its own thread: asks the backend every
// `interval_seconds`, sends each one to its owner and acknowledges it.
//
// Give it clients of its own. Drogon's HttpClient runs one request at a time,
// so on the update loop's clients a reminder would wait for the long poll.
class ReminderLoop {
   public:
    static constexpr int kBatch = 20;

    ReminderLoop(telegram::TelegramApi& tg, backend::BackendApi& backend, int interval_seconds)
        : tg_(tg), backend_(backend), interval_(interval_seconds) {}
    ~ReminderLoop() { stop(); }

    void start();
    void stop();

    // Everything due now. A reminder that could not be sent is left
    // unacknowledged, and the backend offers it again later. Never throws.
    void sendDue(const std::stop_token& stop = {});

   private:
    // Sends unless already sent, then acknowledges.
    void deliver(const Json::Value& reminder);

    telegram::TelegramApi& tg_;
    backend::BackendApi& backend_;
    std::chrono::seconds interval_;
    // Sent, but the acknowledgement did not get through: when offered again
    // they are only acknowledged.
    std::set<std::string> unacknowledged_;
    std::jthread thread_;
};

}  // namespace vdaily::tgbot
