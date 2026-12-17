# Backtest of echobot 1.1.1 exactly as bot/signals.py + bot/bot.py + bot/trader.py trade it,
# on survivor-free Binance USDT-M daily bars (678 perps incl. delisted), real per-coin funding.
#
# usage: python3 -I bt.py DATA_DIR LIB_DIR [--ls LS_DIR] [--every N] [--cost BPS] [--nobot] ...
import sys, os, argparse, numpy as np, pandas as pd

ap = argparse.ArgumentParser()
ap.add_argument("data"); ap.add_argument("lib")
ap.add_argument("--ls", default="")            # positioning (sleeve C) npz dir; empty = 2-sleeve fallback
ap.add_argument("--lsfield", default="first")
ap.add_argument("--every", type=int, default=2)
ap.add_argument("--phase", type=int, default=0)   # first rebalance this many days after the first target day
ap.add_argument("--cost", type=float, default=7.0)   # bps per side (their research default: 5 fee + 2 slip)
ap.add_argument("--lev", type=float, default=2.0)
ap.add_argument("--blend_echo", type=float, default=0.80)
ap.add_argument("--band", type=float, default=0.25)
ap.add_argument("--floor", type=float, default=0.30)
ap.add_argument("--min_gross", type=float, default=1.3)
ap.add_argument("--max_pos", type=int, default=30)
ap.add_argument("--max_gross", type=float, default=3.0)
ap.add_argument("--trail", type=float, default=0.25)
ap.add_argument("--breaker", type=float, default=0.45)
ap.add_argument("--resume", type=int, default=-1)   # days after a breaker until the owner sends /resume (-1 = never)
ap.add_argument("--equity", type=float, default=10000.0)
ap.add_argument("--min_order", type=float, default=5.0)
ap.add_argument("--sleeves", default="")      # e.g. "A", "B", "C", "R": one sleeve alone (vol-targeted, lev applied)
ap.add_argument("--save", default="")
a = ap.parse_args()
sys.path.insert(0, a.lib)
import strategies as st, engine, echo, rift  # the authors' modules, unchanged

D = a.data
c = pd.read_pickle(f"{D}/c.pkl"); qv = pd.read_pickle(f"{D}/qv.pkl"); F = pd.read_pickle(f"{D}/funding.pkl")
EXCLUDE = {"NVDA", "TSLA", "MSTR", "SPY", "QQQ", "INTC", "MU", "MRVL", "AMD", "SNDK", "SKHYNIX", "NOK", "EWY",
           "SOXL", "CRCL", "SPCX", "XAG", "XAU", "XAUT", "PAXG", "CL", "BZ", "SLX", "BILL", "COIN", "GENIUS",
           "CHIP", "BTW", "ZEST"}
keep = [s for s in c.columns if s not in EXCLUDE]
c, qv, F = c[keep], qv[keep], F[keep]
vol = qv / c                                   # base volume, so close*volume = quote volume (as klines)
ret = engine.to_returns(c)
elig = st.eligibility(c, vol, 60, 5_000_000.0, liq_lookback=30)

# ---- signals.compute_targets, vectorised (every window is trailing; equals running it each day) ----
sigT = st.strength_signal(c, lookbacks=(15, 30, 60, 90), strength_vol=30, k=2.0)
wA = st.concentrate(st.ema_ensemble(st.signal_to_weights(sigT, ret, elig, 15), (5, 10, 15)), 10)
wB = echo.residual_continuation(c, ret, elig, beta_window=60, formations=(3, 5, 8), cap=0.10)
wC = None; useC = pd.Series(False, index=c.index)
if a.ls:
    cols = {}
    for s in c.columns:
        f = os.path.join(a.ls, s + ".npz")
        if os.path.exists(f):
            z = np.load(f)
            idx = pd.to_datetime(z["d"].astype(str), utc=True)
            cols[s] = pd.Series(z[a.lsfield].astype(float), index=idx)
    ls = pd.DataFrame(cols).reindex(c.index).reindex(columns=c.columns)
    wC = echo.positioning_sleeve(c, ret, elig, ls, fade=True, lag=1, beta_window=60, cap=0.10)
    # the bot uses sleeve C when its 30-day fetch holds > 200 values (counted over its universe)
    useC = ls.where(elig).notna().sum(axis=1).rolling(30, min_periods=1).sum() > 200
blend2 = 0.5 * wA + 0.5 * wB                     # cfg.blend_trend = 0.50 fallback
if wC is not None:
    blend3 = 0.40 * wA + 0.40 * wB + 0.20 * wC
    blend = blend3.where(useC, blend2, axis=0)
else:
    blend = blend2
wR = rift.rift_weights(c, ret, elig)
if a.sleeves:
    one = {"A": wA, "B": wB, "C": wC, "R": wR}[a.sleeves]
    wv = engine.vol_target(one, ret, "1d", target_vol=0.40, max_leverage=3.0)
else:
    w_echo = engine.vol_target(blend, ret, "1d", target_vol=0.40, max_leverage=3.0)
    w_rift = engine.vol_target(wR, ret, "1d", target_vol=0.40, max_leverage=3.0)
    wv = a.blend_echo * w_echo + (1.0 - a.blend_echo) * w_rift

# ---- per-day post-processing (compute_targets tail) ----
W = wv.to_numpy() * a.lev
T = np.zeros_like(W)
for t in range(W.shape[0]):
    row = W[t]
    nz = np.flatnonzero(np.isfinite(row) & (np.abs(row) > 1e-6))
    if len(nz) == 0: continue
    v = row[nz].copy()
    if a.floor > 0 and len(v) > 5:
        thr = np.quantile(np.abs(v), a.floor)       # pandas Series.quantile default = linear
        g0 = np.abs(v).sum(); m = np.abs(v) >= thr
        nz, v = nz[m], v[m]
        if np.abs(v).sum() > 0: v = v * (g0 / np.abs(v).sum())
    if len(v) > a.max_pos:
        o = np.argsort(-np.abs(v), kind="stable")[: a.max_pos]
        nz, v = nz[o], v[o]
    g = np.abs(v).sum()
    if g > a.max_gross: v = v * (a.max_gross / g); g = a.max_gross
    if 0 < g < a.min_gross: continue                # dust-day skip: stand flat
    T[t, nz] = v

R = ret.to_numpy(); Fm = F.to_numpy(); px = c.to_numpy()
idx = c.index; n, m = R.shape
cps = a.cost / 1e4

def run_bot(T, every, band, trail, breaker, cps):
    E = a.equity; peak = E; h = np.zeros(m); throttled = False; stopped = False; stop_day = None
    eq = np.full(n, np.nan); turn = np.zeros(n); fund = np.zeros(n); costs = np.zeros(n); gross = np.zeros(n)
    events = []
    last_reb = -10**9
    first = int(np.flatnonzero(T.any(axis=1))[0]) + a.phase
    for d in range(n):
        if d > 0:
            r = np.nan_to_num(R[d]); f = np.nan_to_num(Fm[d])
            pnl = float(h @ r); fu = float(h @ f)
            E *= (1.0 + pnl - fu)
            if E <= 0: E = 0.0; eq[d:] = 0.0; events.append((idx[d], "ruin")); break
            h = h * (1.0 + r) / (1.0 + pnl)
            dead = ~np.isfinite(px[d]) & (h != 0)          # delisted: settled by the exchange
            h[dead] = 0.0
            fund[d] = fu
        if stopped and a.resume >= 0 and d - stop_day >= a.resume:
            stopped = False; throttled = False; peak = E; last_reb = -10**9; events.append((idx[d], "resumed"))
        peak = max(peak, E); dd = E / peak - 1.0
        # schedule: the bot trades after the close of bar d (00:05 UTC) when `every` days have passed
        if not stopped and d >= first and d - last_reb >= every:
            last_reb = d
            if breaker > 0 and dd <= -breaker:
                c_ = np.abs(h).sum() * cps; E *= (1 - c_); costs[d] += c_; turn[d] += np.abs(h).sum()
                h[:] = 0; stopped = True; stop_day = d; events.append((idx[d], f"breaker at {dd:.0%}"))
            else:
                if trail > 0:
                    if throttled and dd >= -trail / 2: throttled = False; events.append((idx[d], "throttle off"))
                    elif not throttled and dd <= -trail: throttled = True; events.append((idx[d], f"throttle on {dd:.0%}"))
                tgt = T[d] * (0.5 if throttled else 1.0)
                floor = a.min_order / max(E, 1e-9)
                delta = tgt - h
                is_close = (tgt == 0) & (h != 0); is_new = (h == 0) & (tgt != 0)
                other = ~is_close & ~is_new & ((tgt != 0) | (h != 0))
                trade = np.zeros(m, dtype=bool)
                trade |= is_close
                trade |= is_new & (np.abs(delta) >= floor)
                trade |= other & (np.abs(delta) >= np.maximum(floor, band * np.abs(tgt)))
                dq = np.where(trade, delta, 0.0)
                c_ = np.abs(dq).sum() * cps
                h = h + dq; E *= (1 - c_); costs[d] += c_; turn[d] += np.abs(dq).sum()
        gross[d] = np.abs(h).sum()
        eq[d] = E
    return pd.Series(eq, index=idx), dict(turn=turn, fund=fund, costs=costs, gross=gross, events=events)

def stats(net, name):
    net = net.dropna()
    if len(net) < 30: return f"{name}: too short"
    eqc = (1 + net).cumprod(); yrs = len(net) / 365.0
    cagr = eqc.iloc[-1] ** (1 / yrs) - 1 if eqc.iloc[-1] > 0 else -1
    sh = net.mean() / net.std() * np.sqrt(365) if net.std() > 0 else 0
    mdd = (eqc / eqc.cummax() - 1).min()
    return f"{name:<26} {yrs:4.1f}y  CAGR {cagr*100:7.1f}%  Sharpe {sh:5.2f}  maxDD {mdd*100:6.1f}%  x{eqc.iloc[-1]:.2f}"

start = idx[np.flatnonzero(T.any(axis=1))[0]]
print(f"first target day {start.date()}  | days with C: {int(useC.sum())}  | mean names/day "
      f"{(T != 0).sum(1)[T.any(1)].mean():.1f}  mean gross {np.abs(T).sum(1)[T.any(1)].mean():.2f}  "
      f"flat (dust) days after start: {int((~T.any(1))[idx >= start].sum())}")

# research-style: daily rebalance to target, no band/throttle/breaker (engine.simulate, real funding)
sim = engine.simulate(pd.DataFrame(T, index=idx, columns=c.columns), ret, "1d", cost_per_side=cps, funding_matrix=F)
net_r = sim["net"][idx >= start]
print(stats(net_r, "research (daily, no rules)"))
for lo, hi, lab in [("2020-01-01", "2024-12-31", "  research 2020-2024"), ("2025-01-01", "2026-12-31", "  research 2025-2026"), ("2022-01-01", "2026-12-31", "  research 2022-2026")]:
    print(stats(net_r[lo:hi], lab))
eqs, info = run_bot(T, a.every, a.band, a.trail, a.breaker, cps)
net_b = eqs.pct_change()[idx > start]
print(stats(net_b, f"bot rules (every {a.every}d)"))
for lo, hi, lab in [("2020-01-01", "2024-12-31", "  2020-2024 (their in-sample)"), ("2025-01-01", "2026-12-31", "  2025-2026 (their out-of-sample)")]:
    print(stats(net_b[lo:hi], lab))
yr = eqs[idx >= start].resample("YE").last(); y0 = eqs[idx >= start].iloc[0]
yrr = yr.pct_change(); yrr.iloc[0] = yr.iloc[0] / y0 - 1
ry = (1 + net_r).cumprod().resample("YE").last(); ryr = ry.pct_change(); ryr.iloc[0] = ry.iloc[0] - 1
print("research years: " + "  ".join(f"{t.year}:{x*100:+.0f}%" for t, x in ryr.items()))
print(stats(net_b["2022-01-01":], "  bot 2022-2026"))
print("years: " + "  ".join(f"{t.year}:{x*100:+.0f}%" for t, x in yrr.items()))
sel = idx > start
print(f"turnover/day {info['turn'][sel].mean():.3f}  costs/yr {info['costs'][sel].sum()/ (sel.sum()/365)*100:.1f}%  "
      f"funding/yr {info['fund'][sel].sum()/(sel.sum()/365)*100:+.1f}% (+ = paid)  avg gross {info['gross'][sel].mean():.2f}")
print("events:", "; ".join(f"{t.date()} {e}" for t, e in info["events"][:12]))
if a.save:
    pd.DataFrame({"bot": eqs, "research": (1 + sim["net"].where(idx >= start, 0)).cumprod()}).to_pickle(a.save)

# ---- every schedule offset: the bot's result depends on which days it trades ----
def short(net):
    net = net.dropna(); eqc = (1 + net).cumprod(); yrs = len(net) / 365
    cagr = eqc.iloc[-1] ** (1 / yrs) - 1 if eqc.iloc[-1] > 0 else -1
    sh = net.mean() / net.std() * np.sqrt(365) if net.std() > 0 else 0
    return cagr, sh, (eqc / eqc.cummax() - 1).min()
if a.every > 1:
    curves = []
    print(f"-- all {a.every} schedule offsets (CAGR / Sharpe / maxDD): full | 2020-2024 | 2025-2026 | 2022-2026; breaker")
    saved = a.phase
    for ph in range(a.every):
        a.phase = ph
        e_, inf_ = run_bot(T, a.every, a.band, a.trail, a.breaker, cps)
        nb = e_.pct_change()[idx > start]
        parts = [short(nb), short(nb["2020":"2024"]), short(nb["2025":"2026"]), short(nb["2022":"2026"])]
        brk = [f"{t.date()}" for t, ev in inf_["events"] if ev.startswith("breaker")]
        print(f"   offset {ph}: " + " | ".join(f"{x*100:5.0f}% {y:4.2f} {z*100:4.0f}%" for x, y, z in parts) + f"; {','.join(brk) or '-'}")
        curves.append(e_[idx >= start] / e_[idx >= start].iloc[0])
    a.phase = saved
    tr = sum(curves) / len(curves)
    nt = tr.pct_change().dropna()
    parts = [short(nt), short(nt["2020":"2024"]), short(nt["2025":"2026"]), short(nt["2022":"2026"])]
    print(f"   tranches: " + " | ".join(f"{x*100:5.0f}% {y:4.2f} {z*100:4.0f}%" for x, y, z in parts))
