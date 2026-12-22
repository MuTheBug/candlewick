"""Trend riding: break of an L-hour range in the direction of the market, trailing exit. Variants are averaged over L and stop, never picked one by one."""
import numpy as np, pandas as pd, hours as Hh, trades as Tr
SP = (("2020-07-01", "2022-01-01"), ("2022-01-01", "2023-01-01"), ("2023-01-01", "2024-01-01"), ("2020-07-01", "2024-01-01")); LS = [(L, s) for L in (72, 168, 336) for s in (3., 5.)]
def init(end="2024-01-01"):
    global G, no, M; G = Hh.load(end); no = np.zeros_like(G["U"]); M = {}
def memo(k, f):
    if k not in M: M[k] = f()
    return M[k]
def ch(L, f): return memo((L, f), lambda: (pd.DataFrame(G["h"]).rolling(L, min_periods=L // 2).max() if f == "h" else pd.DataFrame(G["l"]).rolling(L, min_periods=L // 2).min()).shift(1).values.astype(np.float32))
def regime(kind, days):   # +1 / 0 / -1 for the market
    def f():
        if kind == "btc": m = pd.Series(G["lc"][:, G["btc"]])
        else: r = np.nanmean(np.where(G["U"], np.clip(G["r"] / G["vol"], -8, 8), np.nan), 1); m = pd.Series(np.nancumsum(np.nan_to_num(r)))      # equal-risk index of the liquid coins
        return np.where(m > m.rolling(24 * days, min_periods=480).mean(), 1, -1)
    return memo((kind, days), f)
def zret(L):
    def f(): x = np.full_like(G["lc"], np.nan); x[L:] = (G["lc"][L:] - G["lc"][:-L]) / (G["vol"][L:] * L ** .5); return x
    return memo(("z", L), f)
def rank(L): return memo(("rk", L), lambda: pd.DataFrame(np.where(G["U"], zret(L), np.nan)).rank(axis=1, pct=True).values.astype(np.float32))
def fund(d): return memo(("f", d), lambda: pd.DataFrame(G["fund"]).fillna(0).rolling(24 * d, min_periods=24).sum().values.astype(np.float32) / d)
def volr(): return memo("vr", lambda: (lambda q: (q.rolling(24, min_periods=12).mean() / q.rolling(24 * 14, min_periods=96).mean()).values.astype(np.float32))(pd.DataFrame(np.where(G["qv"] > 0, G["qv"], np.nan))))
def entries(L, reg=(("btc", 50),), rs=0., rsL=720, fmax=0., vmin=0., flip=False, side="LS", **_):
    c = G["c"]; a = c > ch(L, "h"); b = c < ch(L, "l"); s = sum(regime(*q) for q in reg)[:, None] if reg else np.zeros((len(c), 1)); XL = XS = no
    if reg: a = a & (s == len(reg)); b = b & (s == -len(reg))
    if rs: a = a & (rank(rsL) > 1 - rs); b = b & (rank(rsL) < rs)
    if fmax: a = a & (fund(3) < fmax); b = b & (fund(3) > -fmax)
    if vmin: a = a & (volr() > vmin); b = b & (volr() > vmin)
    if flip: XL = np.repeat(s < 0, c.shape[1], 1); XS = np.repeat(s > 0, c.shape[1], 1)
    return (a if "L" in side else no), (b if "S" in side else no), XL, XS
def one(L, stop, top=60, risk=.005, cap=.25, gmax=3., delay=1, mult=1., scale=None, tmax=0, **k):
    a, b, XL, XS = entries(L, **k); U = G["U"] & (G["rk"] < top); n, g, nt, w = Tr.run(G["c"], G["vol"], U, G["cost"], G["fund"], a, b, stop, True, tmax, risk, cap, gmax, delay, mult, np.ones(len(G["c"])) if scale is None else scale, XL, XS); return Tr.daily(n), g[4380:].mean(), nt
def mix(ls=LS, **k): R = [one(L, s, **k) for L, s in ls]; return np.mean([r[0] for r in R], 0), np.mean([r[1] for r in R]), sum(r[2] for r in R)
def at_fall(x, d, a, b, fall=.25):   # monthly return if sized for the same worst fall
    lo, hi = .05, 12.
    for _ in range(30):
        m = (lo + hi) / 2; lo, hi = (m, hi) if -Tr.rep(np.maximum(x * m, -.95), d, a, b)["dd"] < fall else (lo, m)
    return lo, Tr.rep(x * lo, d, a, b)
def line(tag, x, g=0, nt=0, sp=SP):
    d = pd.date_range("2020-01-01", periods=len(x)); f, r = at_fall(x, d, *sp[-1]); print(f"{tag:50s} SR " + " ".join(f"{Tr.rep(x, d, *q)['sharpe']:+.2f}" for q in sp) + f" | sized to a 25% fall (x{f:.1f}): {r['month']:+.1%} a month, won {r['won']:.0%}, worst {r['worst']:+.0%} | gross {g * f:.1f} trades {nt}", flush=True)
