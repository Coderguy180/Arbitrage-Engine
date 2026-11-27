#pragma once
// Tracks each opportunity's lifecycle: when it opened, how it evolved, when it closed.
// One CSV row is written per opportunity when it closes (or when the run ends).

#include <map>
#include <ostream>
#include <string>
#include <tuple>

#include "arb/parity.hpp"
#include "arb/types.hpp"

namespace arb {

struct OppKey {
    std::string underlying;
    std::string expiry;
    Paise strike;
    Kind kind;
    bool operator<(const OppKey& o) const {
        return std::tie(underlying, expiry, strike, kind) <
               std::tie(o.underlying, o.expiry, o.strike, o.kind);
    }
};

struct OpenOpp {
    TimeMs start = 0;
    TimeMs last_seen = 0;
    std::int64_t updates = 0;
    Paise first_net = 0;
    Paise peak_net = 0;
    TimeMs peak_ts = 0;
    Paise peak_gross_per_unit = 0;
    Qty max_lots_at_peak = 0;
    Paise costs_at_peak = 0;
};

struct TrackerStats {
    std::int64_t opened = 0;
    std::int64_t closed = 0;
    TimeMs total_duration_ms = 0;
    TimeMs longest_ms = 0;
    Paise best_net = 0;
};

class Tracker {
public:
    Tracker(std::ostream& csv, std::ostream* log) : csv_(csv), log_(log) {
        csv_ << "underlying,expiry,strike,kind,start_ms,end_ms,duration_ms,updates,"
                "first_net_rs,peak_net_rs,peak_ms,peak_gross_per_unit_rs,max_lots_at_peak,"
                "costs_at_peak_rs,status\n";
    }

    // Call after every evaluation of a (strike, kind). `result` may be null
    // (e.g. missing or stale quotes), which counts as "no opportunity".
    void observe(const OppKey& key, TimeMs now, const ParityResult* result, bool is_opp) {
        auto it = open_.find(key);
        if (is_opp && result) {
            if (it == open_.end()) {
                OpenOpp o;
                o.start = o.last_seen = o.peak_ts = now;
                o.updates = 1;
                o.first_net = o.peak_net = result->net;
                o.peak_gross_per_unit = result->gross_per_unit;
                o.max_lots_at_peak = result->max_lots;
                o.costs_at_peak = result->costs.total() + result->exercise_stt;
                open_.emplace(key, o);
                ++stats_.opened;
                if (log_)
                    *log_ << "[OPEN ] " << describe(key) << " net=Rs " << format_rupees(result->net)
                          << " gross/unit=Rs " << format_rupees(result->gross_per_unit)
                          << " max_lots=" << result->max_lots << "\n";
            } else {
                auto& o = it->second;
                o.last_seen = now;
                ++o.updates;
                if (result->net > o.peak_net) {
                    o.peak_net = result->net;
                    o.peak_ts = now;
                    o.peak_gross_per_unit = result->gross_per_unit;
                    o.max_lots_at_peak = result->max_lots;
                    o.costs_at_peak = result->costs.total() + result->exercise_stt;
                }
            }
        } else if (it != open_.end()) {
            close(it, now, "closed");
        }
    }

    // Close everything still open at the end of the run.
    void flush(TimeMs now) {
        while (!open_.empty()) close(open_.begin(), now, "open_at_end");
    }

    const TrackerStats& stats() const { return stats_; }
    std::size_t open_count() const { return open_.size(); }

private:
    static std::string describe(const OppKey& k) {
        return k.underlying + " " + k.expiry + " " + format_rupees(k.strike) + " " + to_string(k.kind);
    }

    void close(std::map<OppKey, OpenOpp>::iterator it, TimeMs end, const char* status) {
        const auto& k = it->first;
        const auto& o = it->second;
        const TimeMs dur = end - o.start;
        csv_ << k.underlying << ',' << k.expiry << ',' << format_rupees(k.strike) << ','
             << to_string(k.kind) << ',' << o.start << ',' << end << ',' << dur << ','
             << o.updates << ',' << format_rupees(o.first_net) << ',' << format_rupees(o.peak_net)
             << ',' << o.peak_ts << ',' << format_rupees(o.peak_gross_per_unit) << ','
             << o.max_lots_at_peak << ',' << format_rupees(o.costs_at_peak) << ',' << status << '\n';
        if (log_)
            *log_ << "[CLOSE] " << describe(k) << " lasted " << dur << " ms, peak net=Rs "
                  << format_rupees(o.peak_net) << "\n";
        ++stats_.closed;
        stats_.total_duration_ms += dur;
        if (dur > stats_.longest_ms) stats_.longest_ms = dur;
        if (o.peak_net > stats_.best_net) stats_.best_net = o.peak_net;
        open_.erase(it);
    }

    std::ostream& csv_;
    std::ostream* log_;
    std::map<OppKey, OpenOpp> open_;
    TrackerStats stats_;
};

}  // namespace arb
