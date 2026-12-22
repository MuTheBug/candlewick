# ninth search, second approach: could 2014-2017 (10-18 coins, daily closes only, Coin Metrics) show the herd effect on plain trend following? First the power, on the same dozen coins in the known years; `u17.py clean` is the one test
import sys, numpy as np, pandas as pd, old as O
from rounds.u12 import B, HERE
FEW = "BTC LTC XRP DOGE DASH XMR VTC MAID DGB ETH XEM XLM DCR ETC REP ZEC".split(); LBS = (10, 20, 40, 80)
def plain(C):      # daily closes [day, coin] -> gross return of an equal-risk trend book (long and short, 20% volatility) by the day held, and herd's mean rank known the evening before
    lc = np.log(C); r = lc.diff(); v = np.sqrt((r ** 2).ewm(halflife=20, min_periods=20).mean()).clip(lower=.01); on = lc.notna() & (lc.notna().cumsum() >= 100); s = sum(np.tanh(lc.diff(k) / (v * k ** .5) * 1.5).fillna(0) for k in LBS) / len(LBS); w = (s / v).where(on, 0).fillna(0).div(on.sum(axis=1).clip(lower=5), axis=0); nx = (C.shift(-1) / C - 1).fillna(0).clip(-.9, 2); g = (w * nx).sum(axis=1); k = .2 / 365 ** .5 / g.ewm(halflife=30, min_periods=30).std().shift(1); x = (g * k.clip(upper=10)).shift(1)
    z = (r / v.shift(1)).clip(-5, 5).where(on); f = (z.mean(axis=1) ** 2); q = (z ** 2).mean(axis=1); h = sum((f.rolling(n).mean() / q.rolling(n).mean()).rolling(365, min_periods=90).rank(pct=True) for n in (10, 20, 40)) / 3; return x, h.shift(1), on.sum(axis=1)
def test(x, h, a, b, n=5000):
    q = pd.DataFrame({"x": x, "h": h})[a:b].dropna(); y = (q.x / q.x.std()).values; e = (q.h - q.h.mean()).values * (y - y.mean()); N = len(e); rg = np.random.default_rng(0); s = rg.integers(0, N, (n, N // 20 + 1)); m = e[((s[:, :, None] + np.arange(20)) % N).reshape(n, -1)[:, :N]].mean(1); z = q.x * (1.5 - q.h); t = [q.x[(q.h > l) & (q.h <= u)] for l, u in ((-1, 1 / 3), (1 / 3, 2 / 3), (2 / 3, 1.01))]
    return f"{N} days, thirds {'/'.join(f'{O.sr(v):+.1f}' for v in t)}, t {e.mean() / m.std():+.1f}, p {np.mean(m - e.mean() <= e.mean()):.3f}, Sharpe {O.sr(q.x):.2f} -> {O.sr(z):.2f}"
if sys.argv[1] == "power":
    for d, P in (("old0/", (0,)), ("", (1, 2, 3))):
        z = np.load(f"{HERE}/data/{d}panel.npz", allow_pickle=True); C = pd.DataFrame(z["close"], pd.DatetimeIndex(z["dates"]), z["syms"]); C = C[[c for c in C if c[:-4] in FEW]]; x, h, n = plain(C)
        for i in P: print(f"{B[i][0][:7]}..{B[i][1][:7]}, {int(n[B[i][0]:B[i][1]].median())} coins, before costs: {test(x, h, *B[i])}")
        if d == "": print(f"2020-07..2026-11 in one: {test(x, h, '2020-07-01', '2026-11-30')}")
else:
    import glob, os; X = {}
    for f in sorted(glob.glob("/home/user/coinmetrics/data/csv/*.csv")):
        n = os.path.basename(f)[:-4]
        if "PriceUSD" not in pd.read_csv(f, nrows=0).columns: continue
        d = pd.read_csv(f, usecols=["time", "PriceUSD"], low_memory=False); q = pd.Series(pd.to_numeric(d["PriceUSD"], errors="coerce").values, pd.to_datetime(d["time"]))[:"2017-12-01"].dropna()
        if len(q) >= 100: X[n] = q
    base = lambda n: n.split("_")[0]; keep = [n for n in X if base(n) not in ("usdt", "dai", "sai", "weth", "wbtc", "tusd", "usdc", "pax") and not (n != base(n) and base(n) in X)]; C = pd.DataFrame({n: X[n] for n in keep}).sort_index().asfreq("D")
    x, h, n = plain(C); print("coins:", " ".join(keep)); print("coins in use on the first of January and July:", {str(k.date())[:7]: int(v) for k, v in n.items() if k.day == 1 and k.month in (1, 7) and k.year > 2013}); print("2015-01..2017-11, before costs:", test(x, h, "2015-01-01", "2017-11-30"))
