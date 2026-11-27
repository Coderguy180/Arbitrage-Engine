#!/usr/bin/env python3
"""Generate synthetic NSE option + futures quotes for testing the engine.

Prices follow put-call-futures parity (Black-76 on the futures price), with
realistic bid/ask spreads. A few short-lived mispricings are injected so the
engine has something to find. This is FAKE data for testing only; replace it
with recorded broker data for real results.

Usage: python3 tools/gen_sample.py --minutes 30 --out data/sample_quotes.csv
"""

import argparse
import math
import random
from datetime import datetime, timedelta, timezone

IST = timezone(timedelta(hours=5, minutes=30))

UNDERLYINGS = {
    # name: (start futures price, strike step, number of strikes each side, lot size)
    "NIFTY": (24100.0, 50, 10, 65),
    "BANKNIFTY": (52300.0, 100, 10, 30),
}


def norm_cdf(x):
    return 0.5 * math.erfc(-x / math.sqrt(2.0))


def black76(F, K, T, vol, r, is_call):
    if T <= 0:
        return max(0.0, F - K) if is_call else max(0.0, K - F)
    sd = vol * math.sqrt(T)
    d1 = (math.log(F / K) + 0.5 * sd * sd) / sd
    d2 = d1 - sd
    df = math.exp(-r * T)
    if is_call:
        return df * (F * norm_cdf(d1) - K * norm_cdf(d2))
    return df * (K * norm_cdf(-d2) - F * norm_cdf(-d1))


def tick_round(x, tick=0.05):
    return max(tick, round(round(x / tick) * tick, 2))


def option_quote(fair, lot):
    # wider spreads for higher-priced and far-from-the-money options
    half = max(0.05, min(2.0, 0.002 * fair + random.choice([0.05, 0.10, 0.15])))
    bid = tick_round(fair - half)
    ask = tick_round(fair + half)
    if ask <= bid:
        ask = round(bid + 0.05, 2)
    return bid, random.randint(1, 20) * lot, ask, random.randint(1, 20) * lot


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--minutes", type=int, default=30)
    ap.add_argument("--date", default="2026-11-25", help="trading day (IST)")
    ap.add_argument("--expiry", default="2026-12-29", help="monthly expiry date")
    ap.add_argument("--anomalies", type=int, default=25, help="mispricings to inject")
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--out", default="data/sample_quotes.csv")
    args = ap.parse_args()
    random.seed(args.seed)

    start = datetime.fromisoformat(args.date).replace(hour=9, minute=15, tzinfo=IST)
    expiry_close = datetime.fromisoformat(args.expiry).replace(hour=15, minute=30, tzinfo=IST)
    start_ms = int(start.timestamp() * 1000)
    step_ms = 250
    n_steps = args.minutes * 60 * 1000 // step_ms
    r, vol = 0.065, 0.13

    # state per underlying
    state = {}
    for u, (F0, step, n, lot) in UNDERLYINGS.items():
        atm = round(F0 / step) * step
        strikes = [atm + i * step for i in range(-n, n + 1)]
        state[u] = {"F": F0, "strikes": strikes, "lot": lot}

    # schedule anomalies: (start_step, duration_steps, underlying, strike, kind, size)
    anomalies = []
    for _ in range(args.anomalies):
        u = random.choice(list(UNDERLYINGS))
        s = random.choice(state[u]["strikes"])
        anomalies.append((
            random.randint(0, n_steps - 40),
            random.randint(2, 30),             # 0.5 s to 7.5 s
            u, s,
            random.choice(["rich_call", "cheap_call"]),
            random.choice([1.5, 2.5, 4.0, 6.0, 10.0, 18.0]),  # points
        ))

    with open(args.out, "w") as f:
        f.write("ts_ms,underlying,expiry,strike,type,bid,bid_qty,ask,ask_qty\n")
        for i in range(n_steps):
            ts = start_ms + i * step_ms
            T = max(0.0, (expiry_close.timestamp() * 1000 - ts) / (365.0 * 86_400_000.0))
            for u, st in state.items():
                st["F"] *= math.exp(random.gauss(0, 0.00004))
                F, lot = st["F"], st["lot"]

                # futures quote every step
                fb, fa = tick_round(F - 0.5), tick_round(F + 0.5)
                f.write(f"{ts},{u},{args.expiry},0,FUT,{fb:.2f},{random.randint(5, 50) * lot},"
                        f"{fa:.2f},{random.randint(5, 50) * lot}\n")

                # each option updates with some probability (like a real snapshot feed)
                for K in st["strikes"]:
                    for is_call in (True, False):
                        if random.random() > 0.35:
                            continue
                        fair = black76(F, K, T, vol, r, is_call)
                        for (a0, dur, au, aK, kind, size) in anomalies:
                            if au == u and aK == K and is_call and a0 <= i < a0 + dur:
                                fair += size if kind == "rich_call" else -size
                        bid, bq, ask, aq = option_quote(max(0.05, fair), lot)
                        typ = "CE" if is_call else "PE"
                        f.write(f"{ts},{u},{args.expiry},{K},{typ},{bid:.2f},{bq},{ask:.2f},{aq}\n")

    print(f"wrote {args.out}: {n_steps} steps, {args.anomalies} injected anomalies")


if __name__ == "__main__":
    main()
