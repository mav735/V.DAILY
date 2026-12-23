#include "ReminderLoop.h"

#include <trantor/utils/Logger.h>

#include <condition_variable>
#include <mutex>

#include "bot/Bot.h"
#include "resources/Catalog.h"

namespace vdaily::tgbot {

namespace {

std::string reminderText(const Json::Value& reminder) {
    const auto& c = resources::Catalog::instance();
    const std::string time = reminder["event_time"].asString();
    const int days = reminder["days_until"].asInt();
    const std::string when =
        days == 0   ? c.render("reminder_today", {{"time", time}})
        : days == 1 ? c.render("reminder_tomorrow", {{"time", time}})
                    : c.render("reminder_on_date",
                               {{"date", bot::formatDate(reminder["event_date"].asString())}, {"time", time}});
    return c.render("reminder", {{"title", reminder["title"].asString()}, {"when", when}});
}

}  // namespace

void ReminderLoop::start() {
    thread_ = std::jthread([this](const std::stop_token& stop) {
        LOG_INFO << "reminder loop: started, every " << interval_.count() << "s";
        std::mutex mutex;
        std::condition_variable_any wake;  // only a stop request wakes it early
        while (!stop.stop_requested()) {
            sendDue(stop);
            std::unique_lock lock(mutex);
            wake.wait_for(lock, stop, interval_, [] { return false; });
        }
        LOG_INFO << "reminder loop: stopped";
    });
}

void ReminderLoop::stop() {
    if (!thread_.joinable()) return;
    thread_.request_stop();
    thread_.join();
}

void ReminderLoop::sendDue(const std::stop_token& stop) {
    // A full batch means there may be more.
    for (int taken = kBatch; taken == kBatch && !stop.stop_requested();) {
        backend::Reply due;
        try {
            due = backend_.dueReminders(kBatch);
        } catch (const std::exception& e) {
            LOG_WARN << "reminder loop: backend unavailable: " << e.what();
            return;
        }
        if (!due.ok()) {
            LOG_ERROR << "reminder loop: reminders/due answered " << due.status << " " << due.code;
            return;
        }
        taken = static_cast<int>(due.body["items"].size());
        for (const auto& reminder : due.body["items"]) {
            if (stop.stop_requested()) return;
            try {
                deliver(reminder);
            } catch (const std::exception& e) {
                LOG_WARN << "reminder loop: reminder " << reminder["id"].asString() << " for tg_id="
                         << reminder["tg_id"].asInt64() << ": " << e.what();
            }
        }
    }
}

void ReminderLoop::deliver(const Json::Value& reminder) {
    const std::string id = reminder["id"].asString();
    if (!unacknowledged_.contains(id)) {
        tg_.sendMessage(reminder["tg_id"].asInt64(), reminderText(reminder));
        unacknowledged_.insert(id);
        LOG_INFO << "reminder loop: sent " << id << " to tg_id=" << reminder["tg_id"].asInt64();
    }
    const backend::Reply reply = backend_.reminderSent(id);
    if (reply.ok() || reply.status == 404) {
        unacknowledged_.erase(id);
    } else {
        LOG_ERROR << "reminder loop: reminders/" << id << "/sent answered " << reply.status << " " << reply.code;
    }
}

}  // namespace vdaily::tgbot
