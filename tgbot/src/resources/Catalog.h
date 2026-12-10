#pragma once

#include <initializer_list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace vdaily::tgbot::resources {

// A zone the user can pick with one tap (FR-25).
struct TimezoneOption {
    std::string zone;   // IANA name, sent to the backend
    std::string label;  // "Москва, UTC+3"
};

// Every text the bot sends, compiled in from resources/messages/*.txt, and the
// timezone list from resources/data/timezones.tsv. Loaded once.
class Catalog {
   public:
    using Param = std::pair<std::string_view, std::string_view>;

    static const Catalog& instance();

    // The message `key` (file stem) with each {name} replaced by its param.
    // An unknown key throws: a typo must fail the tests, not reach a user.
    std::string render(std::string_view key, std::initializer_list<Param> params = {}) const;

    const std::vector<TimezoneOption>& timezones() const { return timezones_; }

    // The label of a zone from the list, or the zone name itself.
    std::string timezoneLabel(std::string_view zone) const;

   private:
    Catalog();

    std::unordered_map<std::string, std::string> messages_;
    std::vector<TimezoneOption> timezones_;
};

}  // namespace vdaily::tgbot::resources
