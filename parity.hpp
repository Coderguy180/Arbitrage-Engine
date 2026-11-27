#pragma once
// Put-call-futures parity: conversions and reversals.
//
//   Synthetic future = K + Call - Put  should equal  Futures price (same expiry)
//
//   Reversal   (synthetic too rich): SELL call @bid, BUY put @ask, BUY future @ask
//       gross per unit = (K + C_bid - P_ask) - F_ask
//   Conversion (synthetic too cheap): BUY call @ask, SELL put @bid, SELL future @bid
//       gross per unit = F_bid - (K + C_ask - P_bid)
//
// Both positions are fully hedged: the payoff at expiry is locked in.

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

#include "arb/config.hpp"
#include "arb/costs.hpp"
#include "arb/types.hpp"

namespace arb {

enum class Kind : std::uint8_t { Conversion, Reversal };

inline const char* to_string(Kind k) {
    return k == Kind::Conversion ? "CONVERSION" : "REVERSAL";
}

struct ParityResult {
    Kind  kind;
    Paise strike = 0;
    Paise gross_per_unit = 0;   // edge per unit before costs
    Qty   lots = 0;             // lots evaluated
    Qty   units = 0;
    Qty   max_lots = 0;         // limited by the smallest displayed quantity across legs
    Paise gross = 0;            // gross_per_unit * units
    Paise financing = 0;        // interest on the net premium until expiry
    CostBreakdown costs;
    Paise exercise_stt = 0;
    Paise net = 0;              // gross + financing - costs - exercise_stt
    std::array<Leg, 3> legs{};
};

inline std::optional<ParityResult> evaluate_parity(Kind kind, Paise K, const Quote& ce,
                                                   const Quote& pe, const Quote& fut,
                                                   Qty lot_size, double years,
                                                   const Config& c) {
    if (!ce.valid() || !pe.valid() || !fut.valid() || lot_size <= 0) return std::nullopt;

    ParityResult r;
    r.kind = kind;
    r.strike = K;

    Paise premium_received_per_unit = 0;  // option premium received (+) or paid (-) today
    Qty available = 0;

    if (kind == Kind::Reversal) {
        r.gross_per_unit = (K + ce.bid - pe.ask) - fut.ask;
        premium_received_per_unit = ce.bid - pe.ask;
        available = std::min({ce.bid_qty, pe.ask_qty, fut.ask_qty});
    } else {
        r.gross_per_unit = fut.bid - (K + ce.ask - pe.bid);
        premium_received_per_unit = pe.bid - ce.ask;
        available = std::min({ce.ask_qty, pe.bid_qty, fut.bid_qty});
    }

    r.max_lots = available / lot_size;
    // Evaluate at the configured size even if the book can't fill it, so the
    // log still shows what the edge would have been. Tradability is judged by max_lots.
    r.lots  = std::max<Qty>(1, std::min(c.lots, std::max<Qty>(r.max_lots, 1)));
    r.units = r.lots * lot_size;
    r.gross = r.gross_per_unit * r.units;

    // Premium received today can earn interest until expiry (or costs interest if paid).
    r.financing = static_cast<Paise>(std::trunc(
        static_cast<double>(premium_received_per_unit) * static_cast<double>(r.units) *
        c.interest_rate * years));

    if (kind == Kind::Reversal) {
        r.legs = {Leg{InstType::CE, Side::Sell, ce.bid, r.units},
                  Leg{InstType::PE, Side::Buy, pe.ask, r.units},
                  Leg{InstType::FUT, Side::Buy, fut.ask, r.units}};
    } else {
        r.legs = {Leg{InstType::CE, Side::Buy, ce.ask, r.units},
                  Leg{InstType::PE, Side::Sell, pe.bid, r.units},
                  Leg{InstType::FUT, Side::Sell, fut.bid, r.units}};
    }
    for (const auto& leg : r.legs) r.costs += leg_cost(leg, c);

    // Holding to expiry: the long option that finishes in the money pays STT on
    // its intrinsic value. Estimated from the current futures mid (final price unknown).
    if (c.include_exercise_stt) {
        const Paise f = fut.mid();
        const Paise intrinsic = (kind == Kind::Reversal) ? std::max<Paise>(0, K - f)   // long put
                                                         : std::max<Paise>(0, f - K);  // long call
        r.exercise_stt = exercise_stt(intrinsic, r.units, c);
    }

    r.net = r.gross + r.financing - r.costs.total() - r.exercise_stt;
    return r;
}

inline bool is_opportunity(const ParityResult& r, const Config& c) {
    return r.max_lots >= 1 && r.net > c.min_net_profit;
}

}  // namespace arb
