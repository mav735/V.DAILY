#include "services/ReminderService.h"

#include <trantor/utils/Logger.h>

#include "repositories/RemindersRepository.h"

namespace vdaily::services {

namespace {

// About five hours of pauses (RemindersRepository): longer than an outage
// worth waiting for, short enough for a user who blocked the bot.
constexpr int kMaxAttempts = 10;
// "Напомни в 10:00" is due when the event begins, so "began" needs slack.
constexpr int kGraceMinutes = 15;

}  // namespace

drogon::Task<std::vector<domain::DueReminder>> ReminderService::takeDue(int limit) {
    repositories::RemindersRepository reminders{db_};
    const std::size_t dropped = co_await reminders.giveUp(kMaxAttempts, kGraceMinutes);
    if (dropped > 0) LOG_WARN << "reminders: gave up on " << dropped << " undelivered or late";
    auto due = co_await reminders.claimDue(limit);
    co_return due;
}

drogon::Task<bool> ReminderService::acknowledge(std::string id) {
    repositories::RemindersRepository reminders{db_};
    const bool known = co_await reminders.markSent(std::move(id));
    co_return known;
}

}  // namespace vdaily::services
