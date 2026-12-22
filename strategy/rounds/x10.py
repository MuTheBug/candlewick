# tenth search, for the app: the numbers its screens show, January 2025 to November 2026, filled an hour after each decision, with and without the short guard (hour by hour, x6.py). The app's own weights (x7.py run) at Normal; every risk level; a $200 account. usage: x10.py
import sys, numpy as np, pandas as pd, ml as M
from rounds.x3 import load, P, f1, small
from rounds.x6 import hourly, prices, days
def stats(d): e = np.cumprod(1 + d.values); m = ((1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1) * 100; return dict(month=(e[-1] ** (30.4375 / len(e)) - 1) * 100, worst=m.min(), best=m.max(), fall=(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min() * 100, day=d.min() * 100, won=int((m > 0).sum()), n=len(m), months=m.round(1).tolist())
if __name__ == "__main__":
    for which, y0, y1 in (("test", "2025-01-01", "2026-11-30"), ("build", "2021-07-01", "2023-12-31")):
        G, mix, eng, bk = load(which); a, b = P[which]; C, F = prices(G); hr = lambda x: int((pd.Timestamp(x) - pd.Timestamp("2020-01-01")).total_seconds() // 3600); h0, h1 = hr(a), min(hr(b), len(C)); cost = (5.5e-4 + G["slip"]).astype(float); vol = np.nan_to_num(G["vol"].values, nan=.1); W = {"as tested": mix}
        if which == "test": W["the app's way"] = np.load("data/x7_w.npz")["W"]
        for nm, w in W.items():
            for lv, sc in (("Low", .5), ("Medium", .75), ("Normal", 1.), ("High", 1.5), ("Max", 2.)):
                if which == "build" and lv != "Normal": continue
                for g in (False, True):
                    e, n, tn = hourly(w.astype(float), C, F, cost, vol, h0, h1, 1, g, 2., 2., .2, 1., sc); d = days(e, a); s = stats(d[y0:y1]); x = f"{which} {nm:14s} {lv:7s}{'guard' if g else '     '} {s['month']:.1f}%/mo worst month {s['worst']:.1f} best {s['best']:.1f} fall {s['fall']:.1f} day {s['day']:.1f} won {s['won']}/{s['n']}"
                    if which == "test": x += f" | 2026 {stats(d['2026-01-01':y1])['month']:.1f}"
                    if lv == "Normal": x += f" | {n / (h1 - h0) * 24:.2f} cut a day, traded {tn / (h1 - h0) * 24:.2f} a day\n   {s['months']}"
                    print(x, flush=True)
        if which == "test":
            for money in (200., 500., 1000., 2000.):
                for nm, w in W.items(): d, h = small(G, w, "2025-01-01", b, money); s = stats(d); print(f"  ${money:.0f} {nm}: {s['month']:.1f}%/mo worst month {s['worst']:.1f} fall {s['fall']:.1f} day {s['day']:.1f} won {s['won']}/{s['n']} | 2026 {stats(d['2026-01-01':])['month']:.1f} | {h:.0f} coins", flush=True)
