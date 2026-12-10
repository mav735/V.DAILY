#include "resources/Catalog.h"

#include <stdexcept>
#include <string>

#include "resources/EmbeddedResources.h"

namespace vdaily::tgbot::resources {

namespace {

// Editors end files with a newline; it is not part of the message.
std::string_view withoutTrailingNewlines(const ResourceEntry& e) {
    unsigned long size = e.size;
    while (size > 0 && (e.data[size - 1] == '\n' || e.data[size - 1] == '\r')) --size;
    return {reinterpret_cast<const char*>(e.data), size};
}

std::vector<TimezoneOption> parseTimezones(std::string_view tsv) {
    std::vector<TimezoneOption> out;
    std::size_t pos = 0;
    while (pos < tsv.size()) {
        std::size_t end = tsv.find('\n', pos);
        if (end == std::string_view::npos) end = tsv.size();
        const std::string_view line = tsv.substr(pos, end - pos);
        pos = end + 1;
        if (line.empty()) continue;
        const std::size_t tab = line.find('\t');
        if (tab == std::string_view::npos || tab == 0 || tab + 1 == line.size()) {
            throw std::runtime_error("timezones.tsv: expected \"zone<TAB>label\": " + std::string(line));
        }
        out.push_back({std::string(line.substr(0, tab)), std::string(line.substr(tab + 1))});
    }
    return out;
}

}  // namespace

Catalog::Catalog() {
    for (unsigned long i = 0; i < kMessagesCount; ++i) {
        messages_.emplace(kMessages[i].name, std::string(withoutTrailingNewlines(kMessages[i])));
    }
    for (unsigned long i = 0; i < kDataCount; ++i) {
        if (std::string_view(kData[i].name) == "timezones") {
            timezones_ = parseTimezones(withoutTrailingNewlines(kData[i]));
        }
    }
    if (timezones_.empty()) throw std::runtime_error("resources/data/timezones.tsv is missing or empty");
}

const Catalog& Catalog::instance() {
    static const Catalog catalog;
    return catalog;
}

std::string Catalog::render(std::string_view key, std::initializer_list<Param> params) const {
    const auto it = messages_.find(std::string(key));
    if (it == messages_.end()) throw std::out_of_range("unknown message: " + std::string(key));
    std::string out = it->second;
    for (const auto& [name, value] : params) {
        const std::string token = "{" + std::string(name) + "}";
        for (std::size_t at = out.find(token); at != std::string::npos; at = out.find(token, at + value.size())) {
            out.replace(at, token.size(), value);
        }
    }
    return out;
}

std::string Catalog::timezoneLabel(std::string_view zone) const {
    for (const auto& tz : timezones_) {
        if (tz.zone == zone) return tz.label;
    }
    return std::string(zone);
}

}  // namespace vdaily::tgbot::resources
