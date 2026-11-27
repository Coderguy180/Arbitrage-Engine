#pragma once
// Engine configuration. Loaded from a simple key=value file (see config/engine.conf).

#include <fstream>
#include <map>
#include <stdexcept>
#include <string>

#include "arb/types.hpp"

namespace arb {

struct Config {
    // ---- Costs (VERIFY all rates against current NSE / broker / tax rules) ----
    Paise  brokerage_per_order = 2000;     // Rs 20 per executed order
    double stt_option_sell     = 0.0015;   // 0.15% of premium (from 1 Apr 2026)
    double stt_option_exercise = 0.0015;   // 0.15% of intrinsic value (from 1 Apr 2026)
    double stt_future_sell     = 0.0005;   // 0.05% of turnover (from 1 Apr 2026)
    double exch_option         = 0.0003503;// exchange txn charge, % of premium (verify)
    double exch_future         = 0.0000173;// exchange txn charge, % of turnover (verify)
    double sebi_fee            = 0.000001; // Rs 10 per crore (verify)
    double stamp_option_buy    = 0.00003;  // buy side only (verify)
    double stamp_future_buy    = 0.00002;  // buy side only (verify)
    double gst                 = 0.18;     // on brokerage + exchange + SEBI charges
    bool   include_exercise_stt = true;    // assume the position is held to expiry

    // ---- Engine behaviour ----
    double interest_rate      = 0.065;     // annual rate for financing the net premium
    TimeMs max_quote_age_ms   = 2000;      // older quotes are treated as stale
    TimeMs max_leg_skew_ms    = 500;       // legs' quote times must be this close together
    Paise  min_net_profit     = 0;         // opportunity only if net profit > this (paise)
    Qty    lots               = 1;         // lots to evaluate per trade
    std::string output_path   = "opportunities.csv";

    // Lot sizes per underlying (VERIFY: NSE revises these about every 6 months)
    std::map<std::string, Qty> lot_size = {{"NIFTY", 65}, {"BANKNIFTY", 30}};

    Qty lot_for(const std::string& underlying) const {
        auto it = lot_size.find(underlying);
        if (it == lot_size.end())
            throw std::runtime_error("no lot size configured for " + underlying);
        return it->second;
    }

    static Config load(const std::string& path) {
        Config c;
        std::ifstream in(path);
        if (!in) throw std::runtime_error("cannot open config: " + path);
        std::string line;
        int line_no = 0;
        while (std::getline(in, line)) {
            ++line_no;
            if (auto h = line.find('#'); h != std::string::npos) line.erase(h);
            auto trim = [](std::string s) {
                const char* ws = " \t\r\n";
                s.erase(0, s.find_first_not_of(ws));
                s.erase(s.find_last_not_of(ws) + 1);
                return s;
            };
            line = trim(line);
            if (line.empty()) continue;
            auto eq = line.find('=');
            if (eq == std::string::npos)
                throw std::runtime_error("bad config line " + std::to_string(line_no));
            std::string key = trim(line.substr(0, eq));
            std::string val = trim(line.substr(eq + 1));

            auto rupees = [&](const std::string& v) {
                auto p = parse_rupees(v);
                if (!p) throw std::runtime_error("bad rupee value for " + key);
                return *p;
            };
            if      (key == "brokerage_per_order")  c.brokerage_per_order = rupees(val);
            else if (key == "stt_option_sell")      c.stt_option_sell = std::stod(val);
            else if (key == "stt_option_exercise")  c.stt_option_exercise = std::stod(val);
            else if (key == "stt_future_sell")      c.stt_future_sell = std::stod(val);
            else if (key == "exch_option")          c.exch_option = std::stod(val);
            else if (key == "exch_future")          c.exch_future = std::stod(val);
            else if (key == "sebi_fee")             c.sebi_fee = std::stod(val);
            else if (key == "stamp_option_buy")     c.stamp_option_buy = std::stod(val);
            else if (key == "stamp_future_buy")     c.stamp_future_buy = std::stod(val);
            else if (key == "gst")                  c.gst = std::stod(val);
            else if (key == "include_exercise_stt") c.include_exercise_stt = (val == "true" || val == "1");
            else if (key == "interest_rate")        c.interest_rate = std::stod(val);
            else if (key == "max_quote_age_ms")     c.max_quote_age_ms = std::stoll(val);
            else if (key == "max_leg_skew_ms")      c.max_leg_skew_ms = std::stoll(val);
            else if (key == "min_net_profit")       c.min_net_profit = rupees(val);
            else if (key == "lots")                 c.lots = std::stoll(val);
            else if (key == "output_path")          c.output_path = val;
            else if (key.rfind("lot_size.", 0) == 0) c.lot_size[key.substr(9)] = std::stoll(val);
            else throw std::runtime_error("unknown config key: " + key);
        }
        return c;
    }
};

}  // namespace arb
