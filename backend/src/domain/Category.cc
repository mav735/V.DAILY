#include "domain/Category.h"

namespace vdaily::domain {

std::string_view toCode(Category c) {
    switch (c) {
        case Category::Calendar: return "calendar";
        case Category::Finance: return "finance";
        case Category::Food: return "food";
        case Category::Task: return "task";
        case Category::Journal: return "journal";
    }
    return {};
}

std::string_view displayName(Category c) {
    switch (c) {
        case Category::Calendar: return "Календарь";
        case Category::Finance: return "Финансы";
        case Category::Food: return "Питание";
        case Category::Task: return "Задачи";
        case Category::Journal: return "Дневник";
    }
    return {};
}

std::optional<Category> parseCategory(std::string_view code) {
    for (Category c : kAllCategories) {
        if (toCode(c) == code) return c;
    }
    return std::nullopt;
}

bool requiresDate(Category c) { return c != Category::Task && c != Category::Journal; }

}  // namespace vdaily::domain
