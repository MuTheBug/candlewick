"""
Bot-exact backtest of echobot 2.0.

Replays the bot day by day with its own code and rules:
  * targets from bot/strategy.py (the function the live bot calls), with the bot's
    EXCLUDE list and config defaults;
  * a coin with no closed bar on the day (delisted or halted) gets no target, and a
    held coin that disappears is settled at its last close;
  * reconciliation like bot/trader.py: closes and new positions always trade (new
    ones only above the minimum order), held positions are resized only when the
    change exceeds max(min order, REBALANCE_BAND x |target|);
  * cost per side on traded notional, real funding on held notional, positions
    drift with prices between rebalances;
  * optional drawdown breaker / throttle exactly as bot.py applies them (off by default).

It first checks that the live code path (last 300 daily bars, only coins listed that
day) gives the same targets as full history on sampled dates.

Data: a folder with daily c.pkl, qv.pkl and funding.pkl (date x coin) as built by
tools/echobot-backtest/daily.py in the candlewick repo.

    python3 backtest_bot.py --data DIR [--cost 7] [--band 0.10] [--equity 10000]
"""
from __future__ import annotations

import argparse
import os
import sys

import numpy as np
import pandas as pd

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "bot"))
import strategy                      # noqa: E402
from signals import EXCLUDE          # noqa: E402

IS_START, IS_END = pd.Timestamp("2020-04-03", tz="UTC"), pd.Timestamp("2024-12-31", tz="UTC")
OOS_START = pd.Timestamp("2025-01-01", tz="UTC")


def load(data):
    c = pd.read_pickle(os.path.join(data, "c.pkl"))
    qv = pd.read_pickle(os.path.join(data, "qv.pkl"))
    F = pd.read_pickle(os.path.join(data, "funding.pkl"))
    keep = [s for s in c.columns if s not in EXCLUDE]
    return c[keep], qv[keep], F.reindex(columns=keep).fillna(0.0)


def conformance(c, qv, W, p, n_dates=12, window=300, seed=1):
    """Max |live - full| target difference over sampled dates."""
    rng = np.random.default_rng(seed)
    days = np.flatnonzero(W.abs().sum(axis=1).to_numpy() > 0)
    days = days[days >= window]
    worst = 0.0
    for t in sorted(rng.choice(days, size=min(n_dates, len(days)), replace=False)):
        listed = c.columns[c.iloc[t].notna()]
        sl = slice(t - window + 1, t + 1)
        Wl, _, _ = strategy.target_weights(c.iloc[sl][listed], qv.iloc[sl][listed], p)
        live = Wl.iloc[-1].reindex(c.columns).fillna(0.0)
        full = W.iloc[t].where(c.iloc[t].notna(), 0.0)
        worst = max(worst, float((live - full).abs().max()))
    return worst


def replay(T, R, Fm, px, idx, *, equity, band, min_order, cost_bps, every=1,
           breaker=0.0, trail=0.0, throttle=0.5):
    n, m = T.shape
    cps = cost_bps / 1e4
    E, peak, h = float(equity), float(equity), np.zeros(m)
    throttled = stopped = False
    eq = np.full(n, np.nan)
    turn, fund, costs, gross = (np.zeros(n) for _ in range(4))
    events, last = [], -10 ** 9
    first = int(np.flatnonzero(np.abs(T).sum(axis=1) > 0)[0])
    for d in range(n):
        if d > 0:
            r, f = np.nan_to_num(R[d]), np.nan_to_num(Fm[d])
            pnl, fu = float(h @ r), float(h @ f)
            E *= 1.0 + pnl - fu
            if E <= 0:
                eq[d:] = 0.0
                events.append((idx[d], "ruin"))
                break
            h = h * (1.0 + r) / (1.0 + pnl)
            h[~np.isfinite(px[d]) & (h != 0)] = 0.0      # delisted: settled at last close
            fund[d] = fu
        peak = max(peak, E)
        dd = E / peak - 1.0
        if not stopped and d >= first and d - last >= every:
            last = d
            if breaker > 0 and dd <= -breaker:
                c_ = np.abs(h).sum() * cps
                E *= 1 - c_; costs[d] += c_; turn[d] += np.abs(h).sum(); h[:] = 0.0
                stopped = True
                events.append((idx[d], f"breaker at {dd:.0%}"))
            else:
                if trail > 0:
                    if throttled and dd >= -trail / 2:
                        throttled = False; events.append((idx[d], "throttle off"))
                    elif not throttled and dd <= -trail:
                        throttled = True; events.append((idx[d], f"throttle on at {dd:.0%}"))
                tgt = T[d] * (throttle if throttled else 1.0)
                floor = min_order / max(E, 1e-9)
                delta = tgt - h
                is_close = (tgt == 0) & (h != 0)
                is_new = (h == 0) & (tgt != 0)
                other = ~is_close & ~is_new & ((tgt != 0) | (h != 0))
                trade = is_close | (is_new & (np.abs(delta) >= floor)) | \
                    (other & (np.abs(delta) >= np.maximum(floor, band * np.abs(tgt))))
                dq = np.where(trade, delta, 0.0)
                c_ = np.abs(dq).sum() * cps
                h = h + dq
                E *= 1 - c_; costs[d] += c_; turn[d] += np.abs(dq).sum()
        gross[d] = np.abs(h).sum()
        eq[d] = E
    return pd.Series(eq, index=idx), dict(turn=turn, fund=fund, costs=costs, gross=gross, events=events)


def stats(net):
    net = net.dropna()
    if len(net) < 30 or net.std() == 0:
        return dict(cagr=np.nan, sh=np.nan, mdd=np.nan, x=np.nan)
    eqc = (1 + net).cumprod()
    yrs = len(net) / 365.0
    cagr = eqc.iloc[-1] ** (1 / yrs) - 1 if eqc.iloc[-1] > 0 else -1.0
    return dict(cagr=cagr, sh=net.mean() / net.std() * np.sqrt(365), mdd=(eqc / eqc.cummax() - 1).min(),
                x=eqc.iloc[-1])


def fmt(s):
    return f"CAGR {s['cagr']*100:6.0f}%  Sharpe {s['sh']:4.2f}  maxDD {s['mdd']*100:4.0f}%"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--data", required=True)
    ap.add_argument("--cost", type=float, default=7.0, help="cost per side, bps")
    ap.add_argument("--band", type=float, default=0.10)
    ap.add_argument("--equity", type=float, default=10_000.0)
    ap.add_argument("--min-order", type=float, default=5.0)
    ap.add_argument("--every", type=int, default=1)
    ap.add_argument("--target-vol", type=float, default=0.80)
    ap.add_argument("--top-n", type=int, default=8)
    ap.add_argument("--breaker", type=float, default=0.0)
    ap.add_argument("--trail", type=float, default=0.0)
    ap.add_argument("--exclude", default="", help="coins never held, e.g. BTC,ETH (small accounts)")
    ap.add_argument("--check", type=int, default=12, help="dates for the live-vs-full check (0 = skip)")
    ap.add_argument("--save", default="")
    a = ap.parse_args()

    c, qv, F = load(a.data)
    p = strategy.Params(target_vol=a.target_vol, top_n=a.top_n)
    excl = [x.strip().upper() for x in a.exclude.split(",") if x.strip()]
    W, elig, scale = strategy.target_weights(c, qv, p, exclude=excl)
    W = W.where(c.notna(), 0.0)                     # the bot cannot see unlisted coins
    if a.check:
        print(f"live path (300 bars, listed coins) vs full history, {a.check} dates: "
              f"max |weight difference| = {conformance(c, qv, W, p, a.check):.2e}")

    idx = c.index
    R = c.pct_change(fill_method=None).to_numpy()
    eqs, info = replay(W.to_numpy(), R, F.to_numpy(), c.to_numpy(), idx, equity=a.equity, band=a.band,
                       min_order=a.min_order, cost_bps=a.cost, every=a.every,
                       breaker=a.breaker, trail=a.trail)
    start = idx[np.flatnonzero(W.abs().sum(axis=1).to_numpy() > 0)[0]]
    net = eqs.pct_change()[idx > start]
    print(f"first trade {start.date()} · cost {a.cost:g} bps/side · band {a.band:g} · "
          f"equity ${a.equity:,.0f} · min order ${a.min_order:g} · every {a.every}d · "
          f"target vol {a.target_vol:.0%} · excluded {','.join(excl) or 'none'} · breaker {a.breaker or 'off'} · throttle {a.trail or 'off'}")
    for lab, x in [("full period      ", net),
                   ("2020-04..2024 (IS)", net[(net.index >= IS_START) & (net.index <= IS_END)]),
                   ("2025-2026 (OOS)   ", net[net.index >= OOS_START]),
                   ("2022-2026         ", net[net.index >= pd.Timestamp("2022-01-01", tz="UTC")])]:
        print(f"  {lab} {fmt(stats(x))}")
    y = eqs[idx >= start].resample("YE").last()
    yr = y.pct_change()
    yr.iloc[0] = y.iloc[0] / a.equity - 1
    print("  years: " + "  ".join(f"{t.year}:{v*100:+.0f}%" for t, v in yr.items()))
    mo = (1 + net).resample("ME").prod() - 1
    sel = idx > start
    yrs = sel.sum() / 365.0
    print(f"  months: median {mo.median()*100:+.1f}%, {int((mo > 0).sum())}/{len(mo)} up, "
          f"worst {mo.min()*100:+.0f}%, best {mo.max()*100:+.0f}% · worst day {net.min()*100:+.0f}%")
    print(f"  turnover/day {info['turn'][sel].mean():.2f} · costs {info['costs'][sel].sum()/yrs*100:.1f}%/yr · "
          f"funding {info['fund'][sel].sum()/yrs*100:+.1f}%/yr (+ = paid) · "
          f"avg gross {info['gross'][sel].mean():.2f}x · positions {int(np.median((W.abs() > 1e-9).sum(axis=1)[sel]))}")
    if info["events"]:
        print("  events: " + "; ".join(f"{t.date()} {e}" for t, e in info["events"][:10]))
    if a.save:
        pd.DataFrame({"equity": eqs, "gross": info["gross"]}, index=idx).to_pickle(a.save)


if __name__ == "__main__":
    main()
