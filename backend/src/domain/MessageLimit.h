#pragma once

#include <cstddef>
#include <optional>
#include <string_view>

namespace vdaily::domain {

// FR-27: text and voice transcripts are limited to 1000 characters, spaces and
// punctuation included. A character is a Unicode code point, so "ё" and an
// emoji count as one each.
inline constexpr std::size_t kMaxMessageChars = 1000;

enum class MessageCheck {
    Ok,
    Empty,        // nothing but whitespace
    TooLong,      // over kMaxMessageChars
    InvalidUtf8,  // not text at all
};

// Code points in valid UTF-8, nullopt for invalid input (overlong forms,
// surrogates, truncated sequences included).
std::optional<std::size_t> utf8Length(std::string_view text);

// The input as received: nothing is trimmed before counting.
MessageCheck checkMessage(std::string_view text);

}  // namespace vdaily::domain
