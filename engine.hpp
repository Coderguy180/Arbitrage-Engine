#pragma once
// The engine: feed ticks in, it updates the chain, re-checks parity where
// something changed, and hands results to the tracker.
//
// Any data source can drive it: a CSV replay (this project) or, later, a live
// broker websocket. Just build a Tick and call on_tick().

#include <algorithm>
#include <ostream>
#include <set>
#include <utility>

#include "arb/chain.hpp"
#include "arb/config.hpp"
#include "arb/dates.hpp"
#include "arb/parity.hpp"
#include "arb/tracker.hpp"

namespace arb {

struct EngineStats {
    std::int64_t ticks = 0;
    std::int64_t evaluations = 0;        // parity checks with all three quotes usable
    std::int64_t skipped_incomplete = 0; // missing or stale leg
    std::int64_t positive_gross = 0;     // gap existed before costs
    std::int64_t positive_net = 0;       // gap survived costs (any size)
    std::int64_t tradable = 0;           // survived costs AND enough quantity
};

class Engine {
public:
    Engine(Config cfg, std::ostream& csv, std::ostream* log)
        : cfg_(std::move(cfg)), tracker_(csv, log) {}

    // Ticks with the same timestamp form one batch (one market snapshot).
    // Parity is checked only once a batch is complete, so the engine never
    // compares a half-updated chain. A new timestamp closes the previous batch.
    void on_tick(const Tick& t) {
        if (batch_open_ && t.ts != batch_ts_) end_batch();
        ++stats_.ticks;
        batch_open_ = true;
        batch_ts_ = last_ts_ = t.ts;
        ExpiryChain& ch = chains_.apply(t);
        if (t.type == InstType::FUT) dirty_all_.insert(&ch);   // future affects every strike
        else dirty_.insert({&ch, t.strike});
    }

    // Evaluate everything touched in the current batch. Call this yourself
    // when a live feed message has been fully applied.
    void end_batch() {
        if (!batch_open_) return;
        for (ExpiryChain* ch : dirty_all_)
            for (auto& [strike, row] : ch->strikes) evaluate_strike(*ch, strike, row, batch_ts_);
        for (auto& [ch, strike] : dirty_)
            if (!dirty_all_.count(ch)) evaluate_strike(*ch, strike, ch->strikes[strike], batch_ts_);
        dirty_all_.clear();
        dirty_.clear();
        batch_open_ = false;
    }

    void finish() {
        end_batch();
        tracker_.flush(last_ts_);
    }

    const EngineStats& stats() const { return stats_; }
    const TrackerStats& tracker_stats() const { return tracker_.stats(); }

private:
    bool fresh(const std::optional<Quote>& q, TimeMs now) const {
        return q && q->valid() && (now - q->ts) <= cfg_.max_quote_age_ms;
    }

    // All three legs must have been quoted close together in time; otherwise
    // the "gap" is usually just one leg's quote lagging behind the others.
    bool in_sync(const Quote& a, const Quote& b, const Quote& c) const {
        const TimeMs lo = std::min({a.ts, b.ts, c.ts});
        const TimeMs hi = std::max({a.ts, b.ts, c.ts});
        return hi - lo <= cfg_.max_leg_skew_ms;
    }

    void evaluate_strike(const ExpiryChain& ch, Paise strike, const StrikeRow& row, TimeMs now) {
        const bool complete = fresh(ch.fut, now) && fresh(row.ce, now) && fresh(row.pe, now) &&
                              in_sync(*ch.fut, *row.ce, *row.pe);
        for (Kind kind : {Kind::Reversal, Kind::Conversion}) {
            OppKey key{ch.underlying, ch.expiry, strike, kind};
            if (!complete) {
                ++stats_.skipped_incomplete;
                tracker_.observe(key, now, nullptr, false);
                continue;
            }
            const auto exp_ms = expiry_close_ms(ch.expiry);
            const double years = exp_ms ? years_to_expiry(now, *exp_ms) : 0.0;
            auto r = evaluate_parity(kind, strike, *row.ce, *row.pe, *ch.fut,
                                     cfg_.lot_for(ch.underlying), years, cfg_);
            if (!r) {
                tracker_.observe(key, now, nullptr, false);
                continue;
            }
            ++stats_.evaluations;
            if (r->gross_per_unit > 0) ++stats_.positive_gross;
            if (r->net > 0) ++stats_.positive_net;
            const bool opp = is_opportunity(*r, cfg_);
            if (opp) ++stats_.tradable;
            tracker_.observe(key, now, &*r, opp);
        }
    }

    Config cfg_;
    ChainStore chains_;
    Tracker tracker_;
    EngineStats stats_;
    TimeMs last_ts_ = 0;
    TimeMs batch_ts_ = 0;
    bool batch_open_ = false;
    std::set<ExpiryChain*> dirty_all_;
    std::set<std::pair<ExpiryChain*, Paise>> dirty_;
};

}  // namespace arb
