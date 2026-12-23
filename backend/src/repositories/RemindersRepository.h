#pragma once

#include <drogon/orm/DbClient.h>
#include <drogon/utils/coroutine.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "domain/Reminder.h"

namespace vdaily::repositories {

// SQL for the reminder queue (FR-14). The bot drains it for all users, so
// these queries are not per owner; rows are created by EntriesRepository.
//
//   pending --claim--> claimed --acknowledged--> sent
//                         | not acknowledged: claimed again after a pause of
//                         | 1, 2, 4 … 60 minutes
//                         +--given up--> failed
class RemindersRepository {
   public:
    explicit RemindersRepository(std::shared_ptr<drogon::orm::DbClient> db) : db_(std::move(db)) {}

    // Claims up to `limit` reminders whose time has come, earliest first.
    // Concurrent callers get different ones.
    drogon::Task<std::vector<domain::DueReminder>> claimDue(int limit);

    // Marks as failed what is no use sending: claimed `max_attempts` times
    // without an acknowledgement, or the event began more than
    // `grace_minutes` ago. Returns how many.
    drogon::Task<std::size_t> giveUp(int max_attempts, int grace_minutes);

    // False when there is no such reminder. Repeating it changes nothing.
    drogon::Task<bool> markSent(std::string id);

   private:
    std::shared_ptr<drogon::orm::DbClient> db_;
};

}  // namespace vdaily::repositories
