#include "domain/User.h"

#include <cctype>

namespace vdaily::domain {

bool looksLikeTimezone(const std::string& name) {
    if (name.empty() || name.size() > 64) return false;
    if (name.front() == '/' || name.back() == '/') return false;
    // posix/ and right/ are alternative tz trees, not user-facing zones.
    if (name.rfind("posix", 0) == 0 || name.rfind("right", 0) == 0) return false;
    char prev = 0;
    for (char c : name) {
        const bool ok = std::isalnum(static_cast<unsigned char>(c)) || c == '/' || c == '_' ||
                        c == '-' || c == '+';
        if (!ok) return false;
        if (c == '/' && prev == '/') return false;
        prev = c;
    }
    return true;
}

}  // namespace vdaily::domain
