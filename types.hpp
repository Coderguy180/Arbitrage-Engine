#pragma once
// Core types. All money is stored as integer paise (1 rupee = 100 paise).
// Never use floating point for prices.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace arb {

using Paise  = std::int64_t;
using Qty    = std::int64_t;   // units (lot size x lots)
using TimeMs = std::int64_t;   // Unix epoch milliseconds (UTC)

enum class InstType : std::uint8_t { CE, PE, FUT };
enum class Side : std::uint8_t { Buy, Sell };

struct Quote {
    TimeMs ts = 0;
    Paise  bid = 0;
    Qty    bid_qty = 0;
    Paise  ask = 0;
    Qty    ask_qty = 0;

    // A quote is usable only if both sides exist and are not crossed.
    bool valid() const {
        return bid > 0 && ask > 0 && ask >= bid && bid_qty > 0 && ask_qty > 0;
    }
    Paise mid() const { return (bid + ask) / 2; }
};

// One market data update for one instrument.
struct Tick {
    TimeMs      ts = 0;
    std::string underlying;   // e.g. "NIFTY", "BANKNIFTY"
    std::string expiry;       // "YYYY-MM-DD"
    Paise       strike = 0;   // 0 for futures
    InstType    type = InstType::FUT;
    Quote       quote;
};

// Parse a rupee string like "123.45", "100", "0.05" into paise exactly.
// Returns nullopt for malformed input or more than 2 non-zero decimals.
inline std::optional<Paise> parse_rupees(std::string_view s) {
    if (s.empty()) return std::nullopt;
    bool neg = false;
    std::size_t i = 0;
    if (s[0] == '-') { neg = true; i = 1; }
    if (i >= s.size()) return std::nullopt;

    Paise whole = 0;
    bool any_digit = false;
    for (; i < s.size() && s[i] != '.'; ++i) {
        if (s[i] < '0' || s[i] > '9') return std::nullopt;
        whole = whole * 10 + (s[i] - '0');
        any_digit = true;
    }
    Paise frac = 0;
    int frac_digits = 0;
    if (i < s.size() && s[i] == '.') {
        ++i;
        for (; i < s.size(); ++i) {
            if (s[i] < '0' || s[i] > '9') return std::nullopt;
            if (frac_digits < 2) {
                frac = frac * 10 + (s[i] - '0');
            } else if (s[i] != '0') {
                return std::nullopt;   // sub-paisa precision not allowed
            }
            ++frac_digits;
            any_digit = true;
        }
    }
    if (!any_digit) return std::nullopt;
    if (frac_digits == 1) frac *= 10;
    Paise v = whole * 100 + frac;
    return neg ? -v : v;
}

inline std::string format_rupees(Paise p) {
    std::string sign = p < 0 ? "-" : "";
    Paise a = p < 0 ? -p : p;
    Paise frac = a % 100;
    return sign + std::to_string(a / 100) + "." + (frac < 10 ? "0" : "") + std::to_string(frac);
}

inline const char* to_string(InstType t) {
    switch (t) {
        case InstType::CE: return "CE";
        case InstType::PE: return "PE";
        default: return "FUT";
    }
}

}  // namespace arb
