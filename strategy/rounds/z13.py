# fourteenth search: what limit orders in the smaller coins really pay, from single trades of 2022-2023. usage: UNI=all z13.py trades SET -> data/z13.npz (then spread_sample.py z13 COINDAYS SHARD NSHARDS) | z13.py read NSHARDS
import os, sys; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, engine2 as E2, rounds.z1 as Z1, rounds.z11 as Z11
if sys.argv[1] == "trades":
    G, bk, P = Z11.start(); W = Z1.trade(G, bk, E2.onto(G, Z1.rows(), Z11.grab(sys.argv[2].split("+"))), Z1.universe(G, 400, 1e6), mg=5.); tr = L.trades(G, W, "2022-07-01", Z1.B); k = G["adv"][tr["t"], tr["i"]] < 2e7; tr = {q: v[k] if np.ndim(v) and len(v) == len(k) else v for q, v in tr.items()}; w = L.windows(G, tr); t = G["t"][tr["t"]]; cb, cs = P["limit"]; m = np.where(tr["q"] > 0, cb[tr["t"], tr["i"]], cs[tr["t"], tr["i"]]); np.savez(f"{L.HOME}/z13.npz", model=m, slip=G["slip"][tr["t"], tr["i"]], adv=G["adv"][tr["t"], tr["i"]], day=np.asarray(t.values.astype("datetime64[D]")), hour=np.asarray(t.hour), syms=G["syms"], **tr, **w); print("trades", len(m), "coin-days", len(set(zip(tr["i"], np.asarray(t.values.astype("datetime64[D]")).astype(str)))))
else:
    z = np.load(f"{L.HOME}/z13.npz", allow_pickle=True); r = np.vstack([np.load(f"{L.HOME}/spread_z13_{i}.npz")["r"] for i in range(int(sys.argv[2]))]); k = r[:, 0].astype(int); adv, model = z["adv"][k], z["model"][k]
    F = dict(market=lambda x: x[:, 2] * 1e4 + 5.5, last=lambda x: x[:, 5] * 1e4 + np.where(x[:, 7] > 0, 2., 5.5), first=lambda x: x[:, 8] * 1e4 + np.where(x[:, 10] > 0, 2., 5.5))
    for lo, hi in ((1e6, 3e6), (3e6, 5e6), (5e6, 1e7), (1e7, 2e7)):
        q = (adv >= lo) & (adv < hi); x = r[q]
        if len(x) < 20: continue
        se = lambda v: f"{np.mean(v):.1f} +- {np.std(v) / len(v) ** .5:.1f}"; print(f"${lo / 1e6:.0f}M to ${hi / 1e6:.0f}M: {q.sum()} trades; half the spread {np.nanmean(x[:, 4]) * 5e3:.1f} bps; paid with fees, bps: a small market order {se(F['market'](x))}; limit, last in the queue {se(F['last'](x))} (filled as limit {np.mean(x[:, 7] > 0):.0%}, after {np.median(x[:, 6]):.1f} min), first in the queue {se(F['first'](x))}; the simulation charges {model[q].mean() * 1e4:.1f}")
