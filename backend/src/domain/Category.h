#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace vdaily::domain {

// The five entry categories (FR-05). Codes match the CHECK constraints in
// migrations/backend/000001_init.up.sql and the API enum in docs/api/openapi.yaml.
enum class Category { Calendar, Finance, Food, Task, Journal };

inline constexpr std::array<Category, 5> kAllCategories{
    Category::Calendar, Category::Finance, Category::Food, Category::Task, Category::Journal};

// Stable code used in the database and the API: "calendar", "finance"...
std::string_view toCode(Category c);

// Russian section name shown to the user: «Календарь», «Финансы»...
std::string_view displayName(Category c);

std::optional<Category> parseCategory(std::string_view code);

// Calendar events, expenses and meals always belong to a date; a task or a
// note may have none (FR-16, FR-19). Mirrors entries_date_required.
bool requiresDate(Category c);

}  // namespace vdaily::domain
