#include "services/EntriesService.h"

#include "domain/EntryFields.h"
#include "repositories/EntriesRepository.h"
#include "repositories/UsersRepository.h"

namespace vdaily::services {

namespace {

drogon::Task<std::optional<std::string>> userId(const std::shared_ptr<drogon::orm::DbClient>& db, std::int64_t tg_id) {
    repositories::UsersRepository users{db};
    const auto user = co_await users.findByTgId(tg_id);
    if (!user) co_return std::nullopt;
    co_return user->id;
}

}  // namespace

bool EntriesService::validRange(const std::string& from, const std::string& to) {
    if (!domain::isIsoDate(from) || !domain::isIsoDate(to)) return false;
    const long days = domain::dayNumber(to) - domain::dayNumber(from) + 1;
    return days >= 1 && days <= kMaxRangeDays;
}

drogon::Task<EntriesService::View> EntriesService::today(std::int64_t tg_id, std::optional<std::string> date) {
    if (date && !domain::isIsoDate(*date)) co_return View{Error::BadRange, {}};
    const auto user = co_await userId(db_, tg_id);
    if (!user) co_return View{Error::UserNotFound, {}};

    repositories::EntriesRepository entries{db_};
    const std::string day = co_await entries.resolveDay(*user, date);
    // Results go to named locals first: no temporaries inside co_await (AGENTS.md).
    auto events = co_await entries.events(*user, day, day);
    auto tasks = co_await entries.tasksDue(*user, day);
    auto expenses = co_await entries.expenses(*user, day, day);
    auto meals = co_await entries.meals(*user, day);
    Json::Value body;
    body["date"] = day;
    body["events"] = std::move(events);
    body["tasks"] = std::move(tasks);
    body["expenses"] = std::move(expenses);
    body["meals"] = std::move(meals);
    co_return View{Error::None, std::move(body)};
}

drogon::Task<EntriesService::View> EntriesService::calendar(std::int64_t tg_id, std::string from, std::string to) {
    if (!validRange(from, to)) co_return View{Error::BadRange, {}};
    const auto user = co_await userId(db_, tg_id);
    if (!user) co_return View{Error::UserNotFound, {}};
    repositories::EntriesRepository entries{db_};
    auto items = co_await entries.events(*user, from, to);
    Json::Value body;
    body["items"] = std::move(items);
    co_return View{Error::None, std::move(body)};
}

drogon::Task<EntriesService::View> EntriesService::expenses(std::int64_t tg_id, std::string from, std::string to) {
    if (!validRange(from, to)) co_return View{Error::BadRange, {}};
    const auto user = co_await userId(db_, tg_id);
    if (!user) co_return View{Error::UserNotFound, {}};
    repositories::EntriesRepository entries{db_};
    auto items = co_await entries.expenses(*user, from, to);
    auto totals = co_await entries.expenseTotals(*user, from, to);
    Json::Value body;
    body["items"] = std::move(items);
    body["totals"] = std::move(totals);
    co_return View{Error::None, std::move(body)};
}

}  // namespace vdaily::services
