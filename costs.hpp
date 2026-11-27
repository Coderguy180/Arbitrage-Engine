#pragma once
// Indian F&O transaction cost model. Each component is rounded up to the paisa.

#include <cmath>

#include "arb/config.hpp"
#include "arb/types.hpp"

namespace arb {

struct Leg {
    InstType type;
    Side     side;
    Paise    price;   // per unit
    Qty      qty;     // units
};

struct CostBreakdown {
    Paise brokerage = 0, stt = 0, exchange = 0, sebi = 0, stamp = 0, gst = 0;
    Paise total() const { return brokerage + stt + exchange + sebi + stamp + gst; }
    CostBreakdown& operator+=(const CostBreakdown& o) {
        brokerage += o.brokerage; stt += o.stt; exchange += o.exchange;
        sebi += o.sebi; stamp += o.stamp; gst += o.gst;
        return *this;
    }
};

inline Paise ceil_paise(double v) {
    // tiny epsilon so exact values (e.g. 175.0) don't round up due to float error
    return static_cast<Paise>(std::ceil(v - 1e-7));
}

inline CostBreakdown leg_cost(const Leg& leg, const Config& c) {
    const bool is_option = leg.type != InstType::FUT;
    const double turnover = static_cast<double>(leg.price) * static_cast<double>(leg.qty);

    CostBreakdown b;
    b.brokerage = c.brokerage_per_order;
    b.exchange  = ceil_paise(turnover * (is_option ? c.exch_option : c.exch_future));
    b.sebi      = ceil_paise(turnover * c.sebi_fee);
    if (leg.side == Side::Sell)
        b.stt = ceil_paise(turnover * (is_option ? c.stt_option_sell : c.stt_future_sell));
    if (leg.side == Side::Buy)
        b.stamp = ceil_paise(turnover * (is_option ? c.stamp_option_buy : c.stamp_future_buy));
    b.gst = ceil_paise(static_cast<double>(b.brokerage + b.exchange + b.sebi) * c.gst);
    return b;
}

// STT charged to the holder of a long in-the-money option at expiry.
inline Paise exercise_stt(Paise intrinsic_per_unit, Qty qty, const Config& c) {
    if (intrinsic_per_unit <= 0) return 0;
    return ceil_paise(static_cast<double>(intrinsic_per_unit) * static_cast<double>(qty) *
                      c.stt_option_exercise);
}

}  // namespace arb
