# twenty-first search (PROTOCOL21.md, rules 5 and 6): the strategy's own profit by the market's phase, and Wyckoff and the classic indicators as strategies of their own, by the textbook, nothing fitted. Choosing years only.
# usage: UNI=all i3.py phases | i3.py alone      (rounds/i1.py make 1, make 2 first)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd
R = "/dev/shm/i1"; COST = 5.8e-4; NAMES = ("accumulation", "markup", "distribution", "markdown")
def phase(place, before): return np.where(~np.isfinite(place) | ~np.isfinite(before), -1, np.where(place > 1, 1, np.where(place < 0, 3, np.where(before < 0, 0, 2))))      # above the old range: markup; under it: markdown; inside it: accumulation after a fall, distribution after a rise
def phases():
    import rounds.g2 as G2
    P = G2.read(); T = []
    for q in (1, 2):
        z = np.load(f"{R}_{q}.npz", allow_pickle=True); e = np.load(f"data/e1_{q}.npz", allow_pickle=True); c = list(z["names"][132:]); M = pd.DataFrame(z["ctx"], pd.DatetimeIndex(e["t"][z["at"]]), columns=c); d = np.log1p(P["none", q, None][0]["limit"]); M = M[M.index.hour == M.index.hour.min()].copy(); M.index = M.index.normalize(); T.append((M, d))
    for w in ("Bitcoin", "average coin"):
        for s in (10, 30):
            print(f"{w}, range of {s} days: the strategy's average day in each phase (days, t against the other days), 2021-07..2023-12 | 2024"); o = []
            for M, d in T:
                f = pd.Series(phase(M[f"{w}: place, {s} d"].values, M[f"{w}: move before, {s} d"].values), M.index).reindex(d.index).ffill(); r = []
                for k in range(4): x, y = d[f == k], d[(f != k) & (f >= 0)]; r.append((x.mean() * 100, len(x), (x.mean() - y.mean()) / np.sqrt(x.var() / max(len(x), 1) + y.var() / len(y)) if len(x) > 5 else np.nan))
                b, a = int(np.argmax([v[0] for v in r])), int(np.argmin([v[0] for v in r])); x, y = d[f == b], d[f == a]; o.append((r, b, a, (x.mean() - y.mean()) / np.sqrt(x.var() / len(x) + y.var() / len(y))))
            for k in range(4): print(f"   {NAMES[k]:13s}" + " | ".join(f"{r[k][0]:+.2f}% ({r[k][1]}, {r[k][2]:+.1f})" for r, _, _, _ in o))
            print("   best and worst: " + " | ".join(f"{NAMES[b]}, {NAMES[a]} (t {t:.1f})" for _, b, a, t in o) + ("   <- the same in both" if o[0][1:3] == o[1][1:3] else ""))
def matrix(z, F, n, shape, names): o = np.full(shape, np.nan, np.float32); o[(z["t"] - 3) // 4, z["i"]] = F[:, names.index(n)]; return o
def alone():
    J = {}
    for q in (1, 2):
        z = dict(np.load(f"{R}_{q}.npz", allow_pickle=True)); e = dict(np.load(f"data/e1_{q}.npz", allow_pickle=True)); F = np.load(f"{R}_{q}_F.npy", mmap_mode="r"); names = list(z["names"]); n4 = (len(e["t"]) - 3) // 4 + 1; shape = (n4, len(e["syms"])); g = lambda n: matrix(z, F, n, shape, names); r = np.nan_to_num(e["r"]).astype(np.float64); c = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(r, 0)]); at = 3 + 4 * np.arange(n4); nx = np.minimum(at + 4, len(r)); r4 = c[nx] - c[at]; t = pd.DatetimeIndex(e["t"][at]); vol = e["vol"][at]; U = np.zeros(shape, bool); U[(z["t"] - 3) // 4, z["i"]] = True; live = (t >= str(e["A"])) & (t < str(e["B"]))
        def hold(ev, bars):      # +1 or -1 from an event on for so many bars of 4 hours, unless a new one comes
            s = pd.DataFrame(np.where(ev != 0, ev, np.nan)).ffill(limit=bars - 1).fillna(0.).values; return np.where(U, s, 0.)
        W = {}
        for s in (3, 10, 30):
            sc, sp, ut, pl, vo, lp = (np.nan_to_num(g(f"{n}, {s} d")) for n in ("accumulation +, distribution -", "spring", "upthrust", "place", "effort", "last point of support")); ev = ((sp > 0) & (sc > 0)) * 1. - ((ut > 0) & (sc < 0)) * 1.; W[f"Wyckoff, {s} d: springs and upthrusts"] = hold(ev, s * 3); br = ((pl > 1) & (sc > 0) & (vo > 0)) * 1. - ((pl < 0) & (sc < 0) & (vo > 0)) * 1.; W[f"Wyckoff, {s} d: breakouts with volume"] = hold(br, s * 3); W[f"Wyckoff, {s} d: all signals"] = hold(np.sign(ev + br + np.sign(np.where(np.abs(lp) > .3, lp, 0.))), s * 3)
        for k in (4, 24):
            rs = g(f"RSI 14, {k} h") + .5; W[f"RSI 30/70, {k} h"] = hold((rs < .3) * 1. - (rs > .7) * 1., 5 * k // 4)
            for n, v in (("MACD", "MACD histogram"), ("Supertrend", "Supertrend"), ("Ichimoku", "Ichimoku cloud"), ("EMA 20/50", "EMA 20/50"), ("OBV", "OBV slope 20"), ("money flow", "CMF 20")): W[f"{n}, {k} h"] = np.where(U, np.sign(np.nan_to_num(g(f"{v}, {k} h"))), 0.)
            bb = np.nan_to_num(g(f"Bollinger place, {k} h")); W[f"Bollinger bands, back inside, {k} h"] = hold((bb < -1) * 1. - (bb > 1) * 1., 5 * k // 4)
        for n, s in W.items():
            for how in ("coins against each other", "each coin by itself"):
                w = s / np.maximum(vol, .005); w = np.where(U & np.isfinite(w), w, 0.)
                if how[0] == "c": m = np.where(U, 1 / np.maximum(vol, .005), 0.); m = np.nan_to_num(m); w = w - m * (w.sum(1) / np.maximum(m.sum(1), 1e-9))[:, None]
                x = (w * r4).sum(1); sd = pd.Series(x).ewm(halflife=180, min_periods=120).std().shift(2).values * (365 * 6) ** .5; k_ = np.nan_to_num(np.minimum(.4 / sd, 10 / np.maximum(np.abs(w).sum(1), 1e-9))); w = w * k_[:, None]; tr = np.abs(np.diff(w, axis=0, prepend=0.)).sum(1); net = pd.Series((w * r4).sum(1) - tr * COST, t)[live].resample("D").sum(); gross = pd.Series((w * r4).sum(1), t)[live].resample("D").sum(); J.setdefault((n, how), []).append((net.mean() / net.std() * 365 ** .5, gross.mean() / gross.std() * 365 ** .5, np.expm1(np.log1p(np.maximum(net, -.9)).mean() * 30.4), tr[live].sum() / live.sum() * 6))
    print("Sharpe after costs (before them), a month at Normal's risk, turnover a day; 2021-07..2023-12 | 2024")
    for how in ("coins against each other", "each coin by itself"):
        print(how); L = [(min(v[0][0], v[1][0]), n, v) for (n, h), v in J.items() if h == how]
        for _, n, v in sorted(L, key=lambda x: -x[0]): print(f"   {n:42s} " + " | ".join(f"{a:+.2f} ({b:+.2f}) {m:+.1%} {u:.1f}x" for a, b, m, u in v) + ("   <- over 1.0 in both" if min(v[0][0], v[1][0]) > 1 else ""))
if __name__ == "__main__": t0 = time.time(); phases() if ARGS[0] == "phases" else alone(); print(round(time.time() - t0), "s")
