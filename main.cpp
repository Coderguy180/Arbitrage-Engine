// parity_engine: replays a CSV of NSE option/futures quotes, checks
// put-call-futures parity at every strike, and logs each arbitrage
// opportunity from the moment it appears until it disappears.
//
// Usage: parity_engine <quotes.csv> [config_file] [--quiet]

#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

#include "arb/config.hpp"
#include "arb/csv_feed.hpp"
#include "arb/engine.hpp"

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: " << argv[0] << " <quotes.csv> [config_file] [--quiet]\n";
        return 1;
    }
    std::string quotes_path = argv[1];
    std::string config_path;
    bool quiet = false;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--quiet") quiet = true;
        else config_path = a;
    }

    try {
        arb::Config cfg = config_path.empty() ? arb::Config{} : arb::Config::load(config_path);

        std::ifstream in(quotes_path);
        if (!in) throw std::runtime_error("cannot open quotes file: " + quotes_path);
        std::ofstream csv(cfg.output_path);
        if (!csv) throw std::runtime_error("cannot write: " + cfg.output_path);

        arb::Engine engine(cfg, csv, quiet ? nullptr : &std::cout);

        std::string line;
        std::int64_t bad_lines = 0, line_no = 0;
        const auto t0 = std::chrono::steady_clock::now();
        while (std::getline(in, line)) {
            ++line_no;
            auto tick = arb::parse_tick_line(line);
            if (!tick) {
                if (line_no > 1 && !line.empty() && line[0] != '#') ++bad_lines;
                continue;
            }
            engine.on_tick(*tick);
        }
        engine.finish();
        const auto t1 = std::chrono::steady_clock::now();
        const double secs = std::chrono::duration<double>(t1 - t0).count();

        const auto& s = engine.stats();
        const auto& ts = engine.tracker_stats();
        auto pct = [](std::int64_t a, std::int64_t b) { return b ? 100.0 * a / b : 0.0; };

        std::cout << std::fixed << std::setprecision(2)
                  << "\n================ SUMMARY ================\n"
                  << "Ticks processed          : " << s.ticks << " (" << bad_lines << " bad lines)\n"
                  << "Parity checks run        : " << s.evaluations << "\n"
                  << "Skipped (missing/stale)  : " << s.skipped_incomplete << "\n"
                  << "Gap before costs (>0)    : " << s.positive_gross << " ("
                  << pct(s.positive_gross, s.evaluations) << "% of checks)\n"
                  << "Gap after costs  (>0)    : " << s.positive_net << " ("
                  << pct(s.positive_net, s.evaluations) << "%)\n"
                  << "Tradable (size >= 1 lot) : " << s.tradable << " ("
                  << pct(s.tradable, s.evaluations) << "%)\n"
                  << "Opportunities found      : " << ts.opened << "\n"
                  << "Average duration         : "
                  << (ts.closed ? static_cast<double>(ts.total_duration_ms) / ts.closed : 0.0) << " ms\n"
                  << "Longest duration         : " << ts.longest_ms << " ms\n"
                  << "Best net profit          : Rs " << arb::format_rupees(ts.best_net) << "\n"
                  << "Processing time          : " << secs << " s ("
                  << (secs > 0 ? s.ticks / secs : 0.0) << " ticks/s)\n"
                  << "Opportunity log written  : " << cfg.output_path << "\n";
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
