#pragma once

#include <cstdint>
#include <functional>
#include <stop_token>
#include <thread>

#include "bot/Bot.h"
#include "telegram/TelegramApi.h"

namespace vdaily::tgbot {

// Long-polls getUpdates on its own thread and hands each update to the Bot,
// one at a time, in arrival order.
class UpdateLoop {
   public:
    UpdateLoop(telegram::TelegramApi& tg, bot::Bot& bot) : tg_(tg), bot_(bot) {}
    ~UpdateLoop() { stop(); }

    // `setup` runs on the loop thread before the first poll (startup calls
    // that must not block Drogon's event loop).
    void start(std::function<void()> setup = {});
    void stop();

   private:
    void run(const std::stop_token& stop, const std::function<void()>& setup);

    telegram::TelegramApi& tg_;
    bot::Bot& bot_;
    std::int64_t next_offset_{0};
    std::jthread thread_;
};

}  // namespace vdaily::tgbot
