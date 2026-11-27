# NSE Options Parity Arbitrage Engine (C++20)

Checks **put-call-futures parity** on Nifty and Bank Nifty options and tracks
every arbitrage opportunity from the moment it appears until it disappears:
how long it lasted, how big it got after Indian transaction costs, and how many
lots were actually available.

No external libraries, no network, no real orders. It replays a CSV of quotes,
so you can run it today. A live broker feed plugs into the same `on_tick()` call later.

---

## What it checks

For every strike K of every expiry, the call and put together form a synthetic future:

```
Synthetic future = K + Call - Put   should equal   Futures price (same expiry)
```

Using the prices you could actually trade at:

| Trade | When | Legs | Gross edge per unit |
|---|---|---|---|
| **Reversal** | Synthetic too rich | Sell call @bid, buy put @ask, buy future @ask | `(K + C_bid - P_ask) - F_ask` |
| **Conversion** | Synthetic too cheap | Buy call @ask, sell put @bid, sell future @bid | `F_bid - (K + C_ask - P_bid)` |

Both are fully hedged: the payoff at expiry is locked in whatever the index does.

Then:

```
net = gross + financing - costs - exercise STT
```

- **Financing:** option premium received (or paid) today, valued until expiry at `interest_rate`.
- **Costs** (per leg, each rounded up to the paisa): brokerage, STT on the sell side
  (0.15% of premium for options, 0.05% for futures), exchange charges, SEBI fee,
  stamp duty on the buy side, and 18% GST on brokerage + exchange + SEBI charges.
- **Exercise STT:** the long option that finishes in the money pays 0.15% of
  intrinsic value at expiry, estimated from the current futures price.

An **opportunity** exists when `net > min_net_profit` **and** at least one full lot
is available on every leg.

### Safeguards against fake signals
- **Bid/ask only:** never the last traded price.
- **Stale quotes:** a leg older than `max_quote_age_ms` makes the check invalid.
- **Leg sync:** all three legs must be quoted within `max_leg_skew_ms` of each other.
  Otherwise the "gap" is usually just one quote lagging behind.
- **Batching:** quotes with the same timestamp are applied together before checking,
  so the engine never compares a half-updated chain.
- **Integer money:** all prices are integer paise. There's no floating-point drift.

---

## Project layout

```
include/arb/
  types.hpp      Paise, Quote, Tick, exact rupee parsing
  dates.hpp      time to expiry (15:30 IST close)
  config.hpp     all costs and settings, loaded from config/engine.conf
  costs.hpp      Indian F&O cost model per leg
  parity.hpp     conversion / reversal evaluation
  chain.hpp      in-memory option chain (underlying -> expiry -> strike -> CE/PE + future)
  tracker.hpp    opportunity lifecycle: open -> update -> close, CSV log
  engine.hpp     glue: ticks in, batch, check changed strikes, track
  csv_feed.hpp   CSV quote parser (replay input)
src/main.cpp     command-line runner + summary
tests/           60 checks, no framework needed
tools/gen_sample.py   synthetic quote generator with injected mispricings
config/engine.conf    rates and settings (VERIFY before trusting results)
```

---

## Build and run

Requirements: a C++20 compiler (g++ 11+ or clang 14+), CMake 3.20+, Python 3 for the generator.
On Windows, use WSL2 + Ubuntu (`sudo apt install build-essential cmake ninja-build python3`).

```bash
cmake -S . -B build -G Ninja        # or omit -G Ninja to use make
cmake --build build
./build/arb_tests                   # should print: 60 checks passed, 0 failed

python3 tools/gen_sample.py --minutes 30 --out data/sample_quotes.csv
./build/parity_engine data/sample_quotes.csv config/engine.conf
```

Add `--quiet` to hide the live OPEN/CLOSE lines and show only the summary.

**In VS Code:** install the *CMake Tools* and *clangd* extensions, open the folder,
choose a kit, and use the status bar to build, run and debug. `compile_commands.json`
is generated automatically so clangd understands the project.

---

## Input format

```
ts_ms,underlying,expiry,strike,type,bid,bid_qty,ask,ask_qty
1795578300000,NIFTY,2026-12-29,0,FUT,24099.50,650,24100.50,975
1795578300000,NIFTY,2026-12-29,24000,CE,262.05,650,262.50,325
1795578300000,NIFTY,2026-12-29,24000,PE,160.00,1300,160.45,650
```

- `ts_ms`: Unix epoch milliseconds (UTC). Rows with the same timestamp form one snapshot.
- Prices and strike in rupees; strike is `0` for futures; `type` is `CE`, `PE` or `FUT`.
- Quantities are in units (lots x lot size), as broker depth feeds report them.

## Output

**Console:** live `[OPEN]` / `[CLOSE]` lines and a summary like:

```
Parity checks run        : 318672
Gap before costs (>0)    : 55811 (17.51% of checks)
Gap after costs  (>0)    : 18 (0.01%)
Opportunities found      : 7
Average duration         : 642.86 ms
Best net profit          : Rs 858.34
Processing time          : 0.26 s (881257 ticks/s)
```

That funnel (gaps before costs, then after costs, then tradable) is the core result of the project.

**`data/opportunities.csv`:** one row per opportunity:

| Column | Meaning |
|---|---|
| `underlying, expiry, strike, kind` | Which parity broke, and which trade captures it |
| `start_ms, end_ms, duration_ms` | When it appeared, when it vanished, how long it lasted |
| `updates` | How many snapshots it stayed alive for |
| `first_net_rs, peak_net_rs, peak_ms` | Net profit when first seen and at its best |
| `peak_gross_per_unit_rs` | Edge per unit before costs at the peak |
| `max_lots_at_peak` | Lots available on the thinnest leg |
| `costs_at_peak_rs` | Total costs at the peak (incl. exercise STT) |
| `status` | `closed`, or `open_at_end` if still alive when the data ended |

### Something you'll notice
Conversions cost far more than reversals (about Rs 970 vs Rs 210 per Nifty lot in the
sample run), because a conversion **sells** the future and pays 0.05% STT on the
whole futures turnover. A reversal buys the future and avoids it. So the engine
finds far fewer profitable conversions. That's a real, explainable effect of Indian tax rules.

---

## Important caveats

- **The sample data is synthetic.** It shows the engine works; it says nothing about
  real markets. Use recorded broker data for real results.
- **Verify every rate** in `config/engine.conf` (exchange charges, SEBI fee, stamp duty,
  lot sizes) against current NSE circulars and your broker's charges page. STT rates
  reflect the Budget 2026 changes effective 1 April 2026.
- Exercise STT is an estimate (the final settlement price isn't known in advance).
- Retail feeds are snapshots, not every exchange event, and real execution adds
  latency and **legging risk** (some legs fill, others move away), which this
  version doesn't simulate yet.
- This project never places orders. Keep it that way: automated order placement
  through broker APIs is regulated under SEBI's retail algo framework.

---

## Next steps

1. **Real data:** write a small Python recorder for your broker's websocket that saves
   quotes in the CSV format above, then replay those files through this engine.
2. **Live mode:** a C++ websocket client (Boost.Beast) that builds `Tick`s and calls
   `engine.on_tick()` and `engine.end_batch()` per message.
3. **More checks:** box spreads (with implied interest rate), the no-arbitrage
   bounds (monotonicity, vertical spreads, butterflies), and implied-forward
   consistency for weekly expiries that have no future.
4. **Paper execution:** fill legs against later quotes with a latency model, and measure legging losses.
5. **Analysis notebook:** durations, a strike x time-of-day heatmap, and how costs
   eat the gross edge.
