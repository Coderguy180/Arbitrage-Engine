#pragma once
// CSV quote feed for replay.
// Format (header optional, '#' lines ignored):
//   ts_ms,underlying,expiry,strike,type,bid,bid_qty,ask,ask_qty
//   1764042300000,NIFTY,2026-12-15,24000,CE,262.05,650,262.50,325
// Prices and strike in rupees; strike is 0 for futures; type is CE, PE or FUT.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "arb/types.hpp"

namespace arb {

inline std::vector<std::string_view> split_csv(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t start = 0;
    while (true) {
        auto pos = line.find(',', start);
        out.push_back(line.substr(start, pos == std::string_view::npos ? std::string_view::npos
                                                                       : pos - start));
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return out;
}

inline std::optional<std::int64_t> parse_int(std::string_view s) {
    if (s.empty()) return std::nullopt;
    std::int64_t v = 0;
    for (char ch : s) {
        if (ch < '0' || ch > '9') return std::nullopt;
        v = v * 10 + (ch - '0');
    }
    return v;
}

inline std::optional<Tick> parse_tick_line(std::string_view line) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.remove_suffix(1);
    if (line.empty() || line[0] == '#') return std::nullopt;
    auto f = split_csv(line);
    if (f.size() != 9) return std::nullopt;

    Tick t;
    auto ts = parse_int(f[0]);
    if (!ts) return std::nullopt;  // also skips the header row
    t.ts = *ts;
    t.underlying = std::string(f[1]);
    t.expiry = std::string(f[2]);
    auto strike = parse_rupees(f[3]);
    if (!strike) return std::nullopt;
    t.strike = *strike;
    if (f[4] == "CE") t.type = InstType::CE;
    else if (f[4] == "PE") t.type = InstType::PE;
    else if (f[4] == "FUT") t.type = InstType::FUT;
    else return std::nullopt;

    auto bid = parse_rupees(f[5]);
    auto bq = parse_int(f[6]);
    auto ask = parse_rupees(f[7]);
    auto aq = parse_int(f[8]);
    if (!bid || !bq || !ask || !aq) return std::nullopt;
    t.quote = Quote{t.ts, *bid, *bq, *ask, *aq};
    return t;
}

}  // namespace arb
