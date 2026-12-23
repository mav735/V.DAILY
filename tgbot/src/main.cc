// V.DAILY Telegram bot: the only component that talks to Telegram
// (docs/architecture.md). Long-polls updates and forwards user input to the
// backend's /v1/internal/* API; sends the reminders the backend has due. No
// database of its own.

#include <drogon/drogon.h>

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>

#include "ReminderLoop.h"
#include "UpdateLoop.h"
#include "backend/BackendClient.h"
#include "bot/Bot.h"
#include "config/BotConfig.h"
#include "resources/Catalog.h"
#include "telegram/BotApiClient.h"

namespace {

void applyLogLevelFromEnv() {
    const char* raw = std::getenv("LOG_LEVEL");
    if (raw == nullptr || *raw == '\0') return;
    const std::string level = raw;
    if (level == "TRACE") drogon::app().setLogLevel(trantor::Logger::kTrace);
    else if (level == "DEBUG") drogon::app().setLogLevel(trantor::Logger::kDebug);
    else if (level == "INFO") drogon::app().setLogLevel(trantor::Logger::kInfo);
    else if (level == "WARN") drogon::app().setLogLevel(trantor::Logger::kWarn);
    else if (level == "ERROR") drogon::app().setLogLevel(trantor::Logger::kError);
}

Json::Value botCommands() {
    Json::Value commands(Json::arrayValue);
    const auto add = [&](const char* name, const char* description) {
        Json::Value c;
        c["command"] = name;
        c["description"] = description;
        commands.append(c);
    };
    add("start", "Начать");
    add("help", "Как пользоваться");
    add("timezone", "Часовой пояс");
    return commands;
}

}  // namespace

int main(int argc, char* argv[]) {
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    const std::string config_path = (argc > 1) ? argv[1] : "config.json";
    drogon::app().loadConfigFile(config_path);
    applyLogLevelFromEnv();

    vdaily::tgbot::config::BotConfig cfg;
    try {
        cfg = vdaily::tgbot::config::BotConfig::fromEnv();
        vdaily::tgbot::resources::Catalog::instance();  // a broken resource fails here, not at a user
    } catch (const std::exception& e) {
        LOG_FATAL << "tgbot: " << e.what();
        return EXIT_FAILURE;
    }

    // HTTP clients bind to Drogon's event loop, so everything is built once it runs.
    std::shared_ptr<vdaily::tgbot::telegram::BotApiClient> tg;
    std::shared_ptr<vdaily::tgbot::backend::BackendClient> backend;
    std::shared_ptr<vdaily::tgbot::bot::Bot> bot;
    std::shared_ptr<vdaily::tgbot::UpdateLoop> loop;
    // The reminder loop's own clients: see ReminderLoop.h.
    std::shared_ptr<vdaily::tgbot::telegram::BotApiClient> reminder_tg;
    std::shared_ptr<vdaily::tgbot::backend::BackendClient> reminder_backend;
    std::shared_ptr<vdaily::tgbot::ReminderLoop> reminders;
    drogon::app().registerBeginningAdvice([&] {
        tg = std::make_shared<vdaily::tgbot::telegram::BotApiClient>(cfg.telegram_api_url, cfg.telegram_bot_token,
                                                                    cfg.getupdates_timeout_seconds);
        backend = std::make_shared<vdaily::tgbot::backend::BackendClient>(cfg.backend_url, cfg.internal_api_secret);
        bot = std::make_shared<vdaily::tgbot::bot::Bot>(
            *tg, *backend, vdaily::tgbot::bot::Settings{cfg.miniapp_url, cfg.max_voice_bytes});
        loop = std::make_shared<vdaily::tgbot::UpdateLoop>(*tg, *bot);
        // Runs on the loop thread: blocking Telegram calls must leave the event loop.
        loop->start([&] {
            try {
                tg->setMyCommands(botCommands());
                if (!cfg.miniapp_url.empty()) {
                    tg->setMiniAppMenuButton(vdaily::tgbot::resources::Catalog::instance().render("open_app_button"),
                                             cfg.miniapp_url);
                }
            } catch (const std::exception& e) {
                LOG_WARN << "tgbot: startup setup failed (bot keeps running): " << e.what();
            }
        });
        reminder_tg = std::make_shared<vdaily::tgbot::telegram::BotApiClient>(
            cfg.telegram_api_url, cfg.telegram_bot_token, cfg.getupdates_timeout_seconds);
        reminder_backend =
            std::make_shared<vdaily::tgbot::backend::BackendClient>(cfg.backend_url, cfg.internal_api_secret);
        reminders = std::make_shared<vdaily::tgbot::ReminderLoop>(*reminder_tg, *reminder_backend,
                                                                  cfg.reminder_poll_seconds);
        reminders->start();
        LOG_INFO << "tgbot: started, backend " << cfg.backend_url;
    });

    drogon::app().run();
    if (reminders) reminders->stop();
    if (loop) loop->stop();
    return EXIT_SUCCESS;
}
