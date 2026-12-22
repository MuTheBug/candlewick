# tenth search, for the app: what a small account keeps. Bybit's smallest order (5 USDT; BTC .001, ETH .01) on the 4-hour grid, an account that stays the same size. usage: x3.py build|test MONEY ...
import os, sys, numpy as np, pandas as pd
import relearn as RL, old as O, engine as E, small_orders as SO, ml as M, rounds.v3 as V3, rounds.v4 as V4
P = {"build": ("2021-07-01", "2024-01-01"), "test": ("2024-01-01", "2026-12-01")}
def f1(d): e = np.cumprod(1 + d.values); m = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; return f"SR {O.sr(d):.2f} {e[-1] ** (30.4375 / len(e)) - 1:+.1%}/mo fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%} worst month {m.min():+.0%}"
def load(which):
    G = V3.grid(P[which][1]); f = f"{E.D}/x3_w_{which}.npz"
    if os.path.exists(f): z = np.load(f); return G, z["mix"], z["eng"], z["bk"]
    import rounds.v8 as V8
    from rounds.v7 import mixed, MIX
    z = np.load(f"{RL.D}/relearn_{'2024-01-01' if which == 'build' else '2026-12-02'}.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms", "vol")}; eng = V4.run(mixed(MIX, "v5" if which == "build" else "v8"), Z, 1.5, 0.); bk = V8.bookgrid(G); mix = M.vt(G, .5 * bk + .5 * eng, .4, max_gross=3., max_w=.25, max_short=.05); np.savez_compressed(f, mix=mix, eng=eng, bk=bk); return G, mix, eng, bk
def small(G, W, a, b, money, how="pool", x=.5, hold=False, band=.2, only=None):      # only: hours (UTC) at which it trades
    P_ = dict(r=G["r"], fund=G["pay"], slip=G["slip"], exec=G["ex"], tradable=G["tradable"], btc=G["btc"], eth=G["eth"]); m = (G["t"] >= a) & (G["t"] < b); y, h = SO.run(P_, W, m, money, how, x, hold=hold, band=band); d = (1 + pd.Series(y, G["t"][m])).resample("D", closed="left").prod() - 1; return d[a:b][:-1] if d.index[-1] >= pd.Timestamp(b) else d[a:b], h
if __name__ == "__main__":
    which = sys.argv[1]; G, mix, eng, bk = load(which); a, b = P[which]
    for money in map(float, sys.argv[2:]):
        for nm, w in (("the app's book", bk), ("half and half", mix)): d, h = small(G, w, a, b, money); print(f"{which} ${money:>7,.0f} {nm:15s} {f1(d)} | {h:.0f} coins", flush=True)
