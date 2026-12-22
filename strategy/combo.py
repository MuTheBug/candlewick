"""Three independent engines on one account: the daily book, trend riding (ride.py), funding collected with the price hedged. Daily returns, by the day they were held.
usage: combo.py dev | test"""
import sys, numpy as np, pandas as pd, engine as E, dev3 as D, trades as Tr
from concurrent.futures import ProcessPoolExecutor
def book(end, vt=.4, mult=1.): D.init(end); x = E.simulate(D.P, D.fin(D.W0, vt), band=.2, cost_mult=mult)["net"]; return pd.Series(x, pd.DatetimeIndex(D.P["dates"]) + pd.Timedelta(days=1))
def ride(end, mult=1., n=6): import ride as R; R.init(end or "2026-12-01"); x = R.mix(flip=True, reg=(("btc", 50), ("all", 50)), mult=mult)[0]; return pd.Series(x, pd.date_range("2020-01-01", periods=len(x)))
def carry(end, n=30, k=5, L=30, mn=.05, mult=1.):   # $1 spot and $1 short perp per $1 of equity, the best-paying k of the n most traded coins; perp taker + 10 bps spot + slippage on both
    D.init(end); P = D.P; T, N = P["close"].shape; full = list(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]); j = [full.index(q) for q in P["syms"]]; pr = np.asarray(np.load(f"{E.D}/prem4.npy", mmap_mode="r")[:T * 6][0::6][:, j]); prem = np.vstack([pr[1:], np.full((1, N), np.nan)])
    ch = np.clip(np.nan_to_num(np.vstack([np.diff(prem, axis=0), np.zeros((1, N))])), -.05, .05); on = np.isfinite(P["close"]); f = np.where(on, np.nan_to_num(P["fund"]), 0); sc = pd.DataFrame(P["fsig"]).where(on).rolling(L, min_periods=L // 2).mean().values
    rk = pd.DataFrame(np.where(on & P["crypto"][None] & (P["age"] > 60) & (P["adv"] > 1e7), P["adv"], np.nan)).rank(axis=1, ascending=False).values; cur = np.zeros(N, bool); W = np.zeros((T, N))
    for t in range(T):
        e = np.where((rk[t] <= n) & np.isfinite(sc[t]) & (sc[t] * 365 > mn), sc[t], -1); o = np.argsort(-e); r = np.empty(N, int); r[o] = np.arange(N); cur &= (e > 0) & (r < 2 * k)
        for q in o[:k]:
            if cur.sum() < k and e[q] > 0: cur[q] = True
        W[t] = cur / k
    x = (W * (f - ch)).sum(1) - (np.abs(np.diff(W, axis=0, prepend=0)) * (1.55e-3 + 2 * P["slip"])).sum(1) * mult; return pd.Series(x, pd.DatetimeIndex(P["dates"]) + pd.Timedelta(days=1))
def job(a): return {"book": book, "ride": ride, "carry": carry}[a[0]](a[1], mult=a[2])
def at(x, sp, fall):
    import ride as R; return R.at_fall(x.values, x.index, *sp, fall=fall)
def show(tag, x, sp, fall=.25):
    r = Tr.rep(x.values, x.index, *sp); f, z = at(x, sp, fall); print(f"  {tag:38s} {Tr.fmt(r)} | sized to a {fall:.0%} fall (x{f:.2f}): {z['month']:+.1%}/mo, won {z['won']:.0%}, worst {z['worst']:+.0%}", flush=True); return z["month"]
if __name__ == "__main__":
    test = sys.argv[1] == "test"; end = None if test else "2025-01-01"; J = [(k, end, m) for m in ((1., 2.) if test else (1.,)) for k in (("book", "carry") if test else ("book", "ride", "carry"))]
    with ProcessPoolExecutor(3) as ex: R = dict(zip([(j[0], j[2]) for j in J], ex.map(job, J)))
    spans = (("2025-01-01", "2026-12-01"), ("2026-01-01", "2026-12-01")) if test else (("2020-07-01", "2024-01-01"), ("2024-01-01", "2025-01-01"))
    for m in sorted({j[2] for j in J}):
        if test: R["ride", m] = R["book", m] * 0      # trend riding was dropped: not looked at
        b, r, c = (R[k, m] for k in ("book", "ride", "carry")); i = b.index.intersection(r.index).intersection(c.index); b, r, c = b[i], r[i], c[i]
        for sp in spans:
            q = (i >= sp[0]) & (i < sp[1]); print(sp, f"costs x{m:.0f}", "correlations book-ride", round(np.corrcoef(b[q], r[q])[0, 1], 2), "book-carry", round(np.corrcoef(b[q], c[q])[0, 1], 2)); fall = -Tr.rep(b.values, i, *sp)["dd"] if test else .25; show("book", b, sp, fall); show("carry", c, sp, fall)
            if not test: show("ride", r, sp)
            for wb, wr, wc in (((1, 0, 1),) if test else ((1, 0, 1), (.8, .4, 0), (.8, .4, 1), (.6, .6, 1), (1, .5, 1))): show(f"book {wb} + ride {wr} + carry {wc}", b * wb + r * wr + c * wc, sp, fall)
