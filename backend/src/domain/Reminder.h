#pragma once

#include <cstdint>
#include <string>

namespace vdaily::domain {

// A reminder whose time has come, with what the bot's message needs (FR-14).
struct DueReminder {
    std::string id;
    std::int64_t tg_id{0};
    std::string remind_at;   // UTC, ISO 8601
    std::string title;
    std::string event_date;  // YYYY-MM-DD, in the event's zone
    std::string event_time;  // HH:MM, in the event's zone
    int days_until{0};       // 0: the event is today in its zone, 1: tomorrow
};

}  // namespace vdaily::domain
