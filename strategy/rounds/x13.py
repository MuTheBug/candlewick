# twelfth test: more trading now that it costs less? On 2021-07..2023-12 only. The app's own forecasts and daily book; only the cost the optimiser reckons with, the band and the orders change.
import sys, os, numpy as np, pandas as pd, limits as L, engine2 as E2, second_trade as ST, rounds.x12 as X12
from rounds.v7 import mixed
A, B = X12.A, X12.B; G = ST.grid(B); bk = ST.book(G); e = np.load(f"{E2.D}/relearn_{B}.npz", allow_pickle=True); mu, U, v = E2.neutral(G, E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed()) * G["vol"])
f = f"{E2.D}/x13_costs.npz"
if not os.path.exists(f): (b1, s1), (b2, s2) = L.matrix(G, A, B, [(0., 1, 15, 0.), (0., 1, 15, 2e-4)]); np.savez(f, b1=b1.astype(np.float32), s1=s1.astype(np.float32), b2=b2.astype(np.float32), s2=s2.astype(np.float32))
C = {k: v_.astype(float) for k, v_ in np.load(f).items()}; mk = L.TAKER + G["slip"].astype(float); half = L.TAKER + .5 * G["slip"].astype(float)
PAY = {"market as assumed": (mk, mk), "market, half the slippage": (half, half), "limit": (C["b1"], C["s1"]), "limit, 2 bps through": (C["b2"], C["s2"])}
def mix(cost, kap): e_ = E2.sized(G, E2.raw(mu, v, cost, G["r"], U, ST.NO, 1, kap, ST.RISK, ST.STEP, 0, 1)); return E2.sized(G, .5 * bk + .5 * e_)
def show(tag, W, band=.2):
    o = []
    for n, (cb, cs) in PAY.items(): net, cost, Q = L.run(G, W, cb, cs, band); d = E2.day(G, net, A, B); k = (G["t"] >= A) & (G["t"] < B); c = np.cumprod(1 + d.values); o.append(f"{n} {c[-1] ** (30.4375 / len(c)) - 1:+.1%} (SR {d.mean() / d.std() * 365 ** .5:.2f}, fall {(c / np.maximum.accumulate(np.r_[1, c])[1:] - 1).min():.0%})")
    print(f"{tag:34s} trades {np.abs(Q[k]).sum() / 914:.2f} a day | " + " | ".join(o), flush=True)
def f1(d): e = np.cumprod(1 + d.values); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; return f"{e[-1] ** (30.4375 / len(e)) - 1:+.1%} (SR {d.mean() / d.std() * 365 ** .5:.2f}, fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%}, worst month {m.min():+.0%}, won {np.mean(m > 0):.0%})"
if __name__ == "__main__" and sys.argv[1] == "years":      # by year, and for small accounts
    W = {k: mix(G["cost"], k) for k in (1.5, 1., .7, .5)}
    for k, w in W.items():
        for n in ("market, half the slippage", "limit", "limit, 2 bps through"):
            d = E2.day(G, L.run(G, w, *PAY[n])[0], A, B); print(f"x{k:<4g} {n:28s} {f1(d)} | by year " + " ".join(f"{(1 + d[str(y)]).prod() ** (30.4375 / len(d[str(y)])) - 1:+.1%}" for y in (2021, 2022, 2023)), flush=True)
    for money in (200., 500., 1000., 5000.):
        for k, n in ((1.5, "market, half the slippage"), (1.5, "limit"), (1., "limit"), (.7, "limit"), (.5, "limit")): d, h, tn, nm = L.small(G, W[k], *PAY[n], money, A, B); print(f"${money:,.0f} x{k:<4g} {n:28s} {f1(d)} | {h:.0f} coins, trades {tn:.2f} a day, {nm:.0f} orders each time", flush=True)
    sys.exit()
if __name__ == "__main__":
    for kap in (1.5, 1., .7, .5, .3, 0.): show(f"cost reckoned x{kap:g}", mix(G["cost"], kap))
    flat = np.full(mk.shape, 5e-4)
    for kap in (1.5, 1., .5): show(f"5 bps for every coin x{kap:g}", mix(flat, kap))
    for band in (.1, .05, .4): show(f"cost reckoned x0.7, band {band:.0%}", mix(G["cost"], .7), band)
