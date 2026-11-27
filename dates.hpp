#pragma once
// Date helpers: time to expiry in years, for the financing adjustment.

#include <cstdint>
#include <optional>
#include <string_view>

#include "arb/types.hpp"

namespace arb {

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
constexpr std::int64_t days_from_civil(std::int64_t y, unsigned m, unsigned d) {
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

// Expiry "YYYY-MM-DD" -> epoch ms at 15:30 IST (10:00 UTC), when NSE F&O closes.
inline std::optional<TimeMs> expiry_close_ms(std::string_view date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return std::nullopt;
    auto num = [&](std::size_t pos, std::size_t len) -> int {
        int v = 0;
        for (std::size_t i = pos; i < pos + len; ++i) {
            if (date[i] < '0' || date[i] > '9') return -1;
            v = v * 10 + (date[i] - '0');
        }
        return v;
    };
    int y = num(0, 4), m = num(5, 2), d = num(8, 2);
    if (y < 0 || m < 1 || m > 12 || d < 1 || d > 31) return std::nullopt;
    const std::int64_t days = days_from_civil(y, static_cast<unsigned>(m), static_cast<unsigned>(d));
    return days * 86'400'000LL + 10LL * 3'600'000LL;
}

inline double years_to_expiry(TimeMs now, TimeMs expiry_ms) {
    if (expiry_ms <= now) return 0.0;
    return static_cast<double>(expiry_ms - now) / (365.0 * 86'400'000.0);
}

}  // namespace arb
