#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <memory>
#include <string>
#include <vector>

#include "domain/Reminder.h"

namespace vdaily::services {

// Reminders of calendar events (FR-14), as a queue for the bot: it asks for
// the due ones, sends them and acknowledges each. Delivery is at least once:
// an unacknowledged reminder is offered again.
class ReminderService {
   public:
    explicit ReminderService(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    // Up to `limit` reminders to send now, earliest first; each is held for
    // the caller for at least a minute. Late ones are included until the
    // event has begun, then dropped.
    drogon::Task<std::vector<domain::DueReminder>> takeDue(int limit);

    // The bot delivered it. False when there is no such reminder.
    drogon::Task<bool> acknowledge(std::string id);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::services
