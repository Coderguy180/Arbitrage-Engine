// Minimal self-contained tests (no external framework needed).
// Build with CMake and run: ./build/arb_tests

#include <iostream>
#include <sstream>
#include <string>

#include "arb/config.hpp"
#include "arb/costs.hpp"
#include "arb/csv_feed.hpp"
#include "arb/dates.hpp"
#include "arb/engine.hpp"
#include "arb/parity.hpp"

static int g_failed = 0, g_passed = 0;
#define CHECK(cond)                                                                \
    do {                                                                           \
        if (cond) { ++g_passed; }                                                  \
        else { ++g_failed; std::cerr << "FAIL " << __FILE__ << ":" << __LINE__     \
                                     << "  " #cond "\n"; }                         \
    } while (0)

using namespace arb;

static Quote q(Paise bid, Paise ask, Qty qty = 650, TimeMs ts = 0) {
    return Quote{ts, bid, qty, ask, qty};
}

void test_parse_rupees() {
    CHECK(parse_rupees("123.45") == 12345);
    CHECK(parse_rupees("0.05") == 5);
    CHECK(parse_rupees("100") == 10000);
    CHECK(parse_rupees("1.2") == 120);
    CHECK(parse_rupees("24000.00") == 2400000);
    CHECK(parse_rupees("1.230") == 123);       // trailing zero is fine
    CHECK(!parse_rupees("1.234").has_value()); // sub-paisa rejected
    CHECK(!parse_rupees("abc").has_value());
    CHECK(!parse_rupees("").has_value());
    CHECK(format_rupees(12345) == "123.45");
    CHECK(format_rupees(-5) == "-0.05");
}

void test_dates() {
    // 2026-11-25 10:00 UTC (15:30 IST)
    auto e = expiry_close_ms("2026-11-25");
    CHECK(e.has_value());
    CHECK(*e == days_from_civil(2026, 11, 25) * 86'400'000LL + 36'000'000LL);
    CHECK(days_from_civil(1970, 1, 1) == 0);
    CHECK(!expiry_close_ms("2026/11/25").has_value());
    CHECK(years_to_expiry(*e, *e) == 0.0);
}

void test_costs() {
    Config c;
    // Sell 65 units of an option at Rs 200: turnover Rs 13,000
    Leg sell{InstType::CE, Side::Sell, 20000, 65};
    auto b = leg_cost(sell, c);
    CHECK(b.brokerage == 2000);
    CHECK(b.stt == 1950);    // 0.15% of Rs 13,000 = Rs 19.50
    CHECK(b.stamp == 0);     // no stamp duty on the sell side
    // Buying pays stamp duty, not STT
    Leg buy{InstType::PE, Side::Buy, 20000, 65};
    auto bb = leg_cost(buy, c);
    CHECK(bb.stt == 0);
    CHECK(bb.stamp == 39);   // 0.003% of Rs 13,000 = Rs 0.39
    CHECK(bb.gst > 0);
    CHECK(exercise_stt(10000, 65, c) == 975);  // 0.15% of Rs 100 x 65 = Rs 9.75
    CHECK(exercise_stt(-5, 65, c) == 0);
}

void test_parity_small_gap_is_not_profitable() {
    Config c;
    // K=24000, C 262.00/263.00, P 160.00/161.00, F 24099.00/24100.00
    // Reversal gross = 24000 + 262 - 161 - 24100 = +1 point per unit
    auto r = evaluate_parity(Kind::Reversal, 2400000, q(26200, 26300), q(16000, 16100),
                             q(2409900, 2410000), 65, 20.0 / 365.0, c);
    CHECK(r.has_value());
    CHECK(r->gross_per_unit == 100);
    CHECK(r->gross == 6500);         // Rs 65 for one lot
    CHECK(r->net < 0);               // costs wipe it out
    CHECK(!is_opportunity(*r, c));
}

void test_parity_big_gap_is_profitable() {
    Config c;
    // Call bid jumps to 300: reversal gross = 24000 + 300 - 161 - 24100 = 39 points
    auto r = evaluate_parity(Kind::Reversal, 2400000, q(30000, 30100), q(16000, 16100),
                             q(2409900, 2410000), 65, 20.0 / 365.0, c);
    CHECK(r.has_value());
    CHECK(r->gross_per_unit == 3900);
    CHECK(r->net > 0);
    CHECK(r->max_lots == 10);        // 650 units shown / 65 lot
    CHECK(is_opportunity(*r, c));

    // The opposite trade (conversion) must be deeply negative at the same prices
    auto conv = evaluate_parity(Kind::Conversion, 2400000, q(30000, 30100), q(16000, 16100),
                                q(2409900, 2410000), 65, 20.0 / 365.0, c);
    CHECK(conv.has_value());
    CHECK(conv->gross_per_unit < 0);
    CHECK(!is_opportunity(*conv, c));
}

void test_thin_book_is_not_tradable() {
    Config c;
    // Same big gap, but only 30 units shown on the call bid (less than 1 lot)
    Quote ce{0, 30000, 30, 30100, 650};
    auto r = evaluate_parity(Kind::Reversal, 2400000, ce, q(16000, 16100),
                             q(2409900, 2410000), 65, 20.0 / 365.0, c);
    CHECK(r.has_value());
    CHECK(r->max_lots == 0);
    CHECK(!is_opportunity(*r, c));
}

void test_invalid_quotes() {
    Config c;
    Quote crossed{0, 26400, 650, 26300, 650};  // bid > ask
    auto r = evaluate_parity(Kind::Reversal, 2400000, crossed, q(16000, 16100),
                             q(2409900, 2410000), 65, 0.05, c);
    CHECK(!r.has_value());
}

void test_csv_parsing() {
    auto t = parse_tick_line("1764042300000,NIFTY,2026-12-15,24000,CE,262.05,650,262.50,325");
    CHECK(t.has_value());
    CHECK(t->type == InstType::CE);
    CHECK(t->strike == 2400000);
    CHECK(t->quote.bid == 26205);
    CHECK(t->quote.ask_qty == 325);
    CHECK(!parse_tick_line("ts_ms,underlying,expiry,strike,type,bid,bid_qty,ask,ask_qty").has_value());
    CHECK(!parse_tick_line("# comment").has_value());
    CHECK(!parse_tick_line("1,NIFTY,2026-12-15,24000,XX,1,1,1,1").has_value());
}

static Tick tick(TimeMs ts, InstType type, Paise strike, Paise bid, Paise ask) {
    Tick t;
    t.ts = ts;
    t.underlying = "NIFTY";
    t.expiry = "2026-12-15";
    t.strike = strike;
    t.type = type;
    t.quote = Quote{ts, bid, 650, ask, 650};
    return t;
}

void test_engine_tracks_lifecycle() {
    Config c;
    std::ostringstream csv;
    Engine e(c, csv, nullptr);
    const TimeMs t0 = *expiry_close_ms("2026-11-25");  // 20 days before expiry
    // Fair quotes: no opportunity
    e.on_tick(tick(t0, InstType::FUT, 0, 2409900, 2410000));
    e.on_tick(tick(t0, InstType::CE, 2400000, 26200, 26300));
    e.on_tick(tick(t0, InstType::PE, 2400000, 16000, 16100));
    e.end_batch();
    CHECK(e.tracker_stats().opened == 0);
    // Call bid jumps: reversal opens
    e.on_tick(tick(t0 + 500, InstType::CE, 2400000, 30000, 30100));
    e.end_batch();
    CHECK(e.tracker_stats().opened == 1);
    // Refresh other legs while the gap persists (keeps quotes fresh)
    e.on_tick(tick(t0 + 1000, InstType::FUT, 0, 2409900, 2410000));
    e.on_tick(tick(t0 + 1000, InstType::PE, 2400000, 16000, 16100));
    e.end_batch();
    CHECK(e.tracker_stats().closed == 0);
    // Gap disappears 1.5 s after it opened
    e.on_tick(tick(t0 + 2000, InstType::CE, 2400000, 26200, 26300));
    e.end_batch();
    CHECK(e.tracker_stats().closed == 1);
    CHECK(e.tracker_stats().longest_ms == 1500);
    CHECK(csv.str().find("REVERSAL") != std::string::npos);
    CHECK(csv.str().find(",closed") != std::string::npos);
}

void test_stale_quotes_close_opportunity() {
    Config c;
    c.max_quote_age_ms = 1000;
    std::ostringstream csv;
    Engine e(c, csv, nullptr);
    const TimeMs t0 = *expiry_close_ms("2026-11-25");  // 20 days before expiry
    e.on_tick(tick(t0, InstType::FUT, 0, 2409900, 2410000));
    e.on_tick(tick(t0, InstType::PE, 2400000, 16000, 16100));
    e.on_tick(tick(t0, InstType::CE, 2400000, 30000, 30100));
    e.end_batch();
    CHECK(e.tracker_stats().opened == 1);
    // 5 s later only the call updates; the put and future quotes are now stale
    e.on_tick(tick(t0 + 5000, InstType::CE, 2400000, 30000, 30100));
    e.end_batch();
    CHECK(e.tracker_stats().closed == 1);
}

void test_out_of_sync_legs_are_ignored() {
    Config c;
    c.max_leg_skew_ms = 500;
    std::ostringstream csv;
    Engine e(c, csv, nullptr);
    const TimeMs t0 = *expiry_close_ms("2026-11-25");
    e.on_tick(tick(t0, InstType::FUT, 0, 2409900, 2410000));
    e.on_tick(tick(t0, InstType::PE, 2400000, 16000, 16100));
    e.end_batch();
    // The mispriced call arrives 800 ms after the other legs: too far apart to trust
    e.on_tick(tick(t0 + 800, InstType::CE, 2400000, 30000, 30100));
    e.end_batch();
    CHECK(e.tracker_stats().opened == 0);
}

void test_same_timestamp_is_one_batch() {
    Config c;
    std::ostringstream csv;
    Engine e(c, csv, nullptr);
    const TimeMs t0 = *expiry_close_ms("2026-11-25");
    e.on_tick(tick(t0, InstType::FUT, 0, 2409900, 2410000));
    e.on_tick(tick(t0, InstType::CE, 2400000, 26200, 26300));
    e.on_tick(tick(t0, InstType::PE, 2400000, 16000, 16100));
    // Next snapshot: the future moves first, then the options catch up at the
    // same timestamp. Checked as one batch, the chain is consistent: no opportunity.
    e.on_tick(tick(t0 + 250, InstType::FUT, 0, 2419900, 2420000));
    e.on_tick(tick(t0 + 250, InstType::CE, 2400000, 32200, 32300));
    e.on_tick(tick(t0 + 250, InstType::PE, 2400000, 12000, 12100));
    e.finish();
    CHECK(e.tracker_stats().opened == 0);
}

int main() {
    test_parse_rupees();
    test_dates();
    test_costs();
    test_parity_small_gap_is_not_profitable();
    test_parity_big_gap_is_profitable();
    test_thin_book_is_not_tradable();
    test_invalid_quotes();
    test_csv_parsing();
    test_engine_tracks_lifecycle();
    test_stale_quotes_close_opportunity();
    test_out_of_sync_legs_are_ignored();
    test_same_timestamp_is_one_batch();
    std::cout << g_passed << " checks passed, " << g_failed << " failed\n";
    return g_failed == 0 ? 0 : 1;
}
