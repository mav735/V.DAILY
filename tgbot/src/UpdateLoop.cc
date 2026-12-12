#include "UpdateLoop.h"

#include <trantor/utils/Logger.h>

#include <algorithm>
#include <chrono>

#include "telegram/Update.h"

namespace vdaily::tgbot {

namespace {

// Sleeps in one-second slices; true when asked to stop.
bool sleepOrStop(int seconds, const std::stop_token& stop) {
    for (int i = 0; i < seconds; ++i) {
        if (stop.stop_requested()) return true;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    return stop.stop_requested();
}

}  // namespace

void UpdateLoop::start(std::function<void()> setup) {
    thread_ = std::jthread([this, setup = std::move(setup)](std::stop_token stop) { run(stop, setup); });
}

void UpdateLoop::stop() {
    if (!thread_.joinable()) return;
    thread_.request_stop();
    thread_.join();
}

void UpdateLoop::run(const std::stop_token& stop, const std::function<void()>& setup) {
    if (setup) setup();
    LOG_INFO << "update loop: started";
    int backoff = 0;
    while (!stop.stop_requested()) {
        std::vector<Json::Value> raw;
        try {
            raw = tg_.getUpdates(next_offset_);
            backoff = 0;
        } catch (const std::exception& e) {
            backoff = backoff == 0 ? 2 : std::min(backoff * 2, 30);
            LOG_WARN << "update loop: getUpdates failed, retry in " << backoff << "s: " << e.what();
            if (sleepOrStop(backoff, stop)) break;
            continue;
        }
        for (const auto& item : raw) {
            const telegram::Update update = telegram::parseUpdate(item);
            // Confirm before handling: a crash on one update must not replay it forever.
            next_offset_ = std::max(next_offset_, update.update_id + 1);
            bot_.handle(update);
        }
    }
    LOG_INFO << "update loop: stopped";
}

}  // namespace vdaily::tgbot
