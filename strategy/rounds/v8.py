# tenth search: the one test, 2024-01..2026-11. `v8.py fit NAME` for each of the six models (and `fit NAME once`: never fitted again), then `v8.py test`
import sys, os, time, numpy as np, pandas as pd
os.environ["END"], os.environ["FIRST"] = "2026-12-02", "2024-01-01"
import relearn as RL, old as O, engine as E, rounds.v3 as V3, rounds.v4 as V4
from rounds.v5 import data, daily
from rounds.v7 import MIX, mixed
END = "2026-12-02"; B = (("2024", "2024-01-01", "2025-01-01"), ("2025-01..2026-11", "2025-01-01", "2026-12-01")); SM = dict(num_leaves=15, min_data_in_leaf=5000); CFG = {"small12": (12, SM), "small": (24, SM), "small48": (48, SM), "h12": (12, {}), "base": (24, {}), "h48": (48, {})}
def fit(n, once=False): H, par = CFG[n]; t = time.time(); Z = data(END); p = RL.walk(Z, H, "2024-01-01", END, None, 60 if once else 3, 200, 1, {"num_threads": 1, **par}); np.save(f"{RL.D}/v8{'once' if once else ''}_{n}.npy", daily(p, H).astype(np.float32)); print(n, "once" if once else "", round(time.time() - t), "s", flush=True)
def bookgrid(G):      # the app's daily targets on the 4-hour grid: decided at 00:00, held until the next one
    z = np.load(f"{E.D}/u8_w.npz", allow_pickle=True); W, d = z["W"], pd.DatetimeIndex(z["dates"]); ix = {s: i for i, s in enumerate(z["syms"])}; c = [ix.get(s, -1) for s in G["syms"]]; W = np.where(np.array(c) >= 0, W[:, c], 0.); k = ((G["t"] - pd.Timestamp("2020-01-01")) // pd.Timedelta(days=1)).values - 1; return np.where((k >= 0)[:, None], W[np.clip(k, 0, len(W) - 1)], 0.)
def at(x, fall):
    x = np.asarray(x); f = lambda k: (lambda e: ((e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(), e[-1]))(np.cumprod(1 + np.maximum(x * k, -.95))); lo, hi = .05, 8.
    for _ in range(40): c = (lo + hi) / 2; lo, hi = (c, hi) if -f(c)[0] < fall else (lo, c)
    return f(lo)[1] ** (30.4375 / len(x)) - 1
def test():
    Z = data(END); Z.pop("X"); G = V3.grid("2026-12-01"); eng = V4.run(mixed(MIX, "v8"), Z, 1.5, 0.); once = V4.run(mixed(MIX, "v8once"), Z, 1.5, 0.); bk = bookgrid(G); mix = lambda q, e=eng: V4.M.vt(G, (1 - q) * bk + q * e, .4, max_gross=3., max_w=.25, max_short=.05)
    V = {"half book, half engine (candidate)": mix(.5), "engine alone": eng, "  a third in the engine": mix(1 / 3), "  two thirds in the engine": mix(2 / 3), "  engine never fitted again, alone": once, "  engine never fitted again, half": mix(.5, once), "app's book on this grid": bk}; real = pd.read_pickle(f"{E.D}/u8_book_new.pkl"); R = {}
    for m in (1., 2.):
        R["app's book", m] = real[m]
        for k, w in V.items(): s = V4.M.sim(G, w, mult=m); R[k, m] = (1 + pd.Series(s["net"], G["t"])).resample("D", closed="left").prod() - 1
    pd.to_pickle(R, f"{E.D}/v8_test.pkl"); show(R)
def show(R):
    dd = lambda x: (lambda e: -(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min())(np.cumprod(1 + np.asarray(x)))
    for m in (1., 2.):
        print(f"== costs x{m:.0f}")
        for k in dict.fromkeys(q[0] for q in R):
            o = []; b0, x0 = R["app's book", m]["2024-01-01":"2026-11-30"], R[k, m]["2024-01-01":"2026-11-30"]
            for t, a, b in B: x, bb = x0[a:b], b0[a:b]; x, bb = x[x.index < b], bb[bb.index < b]; mo = (1 + x).groupby(x.index.strftime("%Y-%m")).prod() - 1; o.append(f"{t}: SR {O.sr(x):.2f} {(1 + x).prod() ** (30.4375 / len(x)) - 1:+.1%}/mo won {np.mean(mo > 0):.0%} worst {mo.min():+.0%} fall {-dd(x):.0%}, same fall {at(x, dd(bb)):+.1%}")
            g = x0 / x0.std() - b0.reindex(x0.index) / b0.std(); N = len(g); rg = np.random.default_rng(0); s = rg.integers(0, N, (5000, N // 20 + 1)); bt = g.values[((s[:, :, None] + np.arange(20)) % N).reshape(5000, -1)[:, :N]].mean(1); print(f"{k:36s} " + " | ".join(o) + (f" | gain {g.mean() * 365 ** .5:+.2f}, luck p {np.mean(bt - g.mean() >= g.mean()):.3f}, corr {np.corrcoef(x0, b0.reindex(x0.index))[0, 1]:+.2f}" if k != "app's book" else ""), flush=True)
if __name__ == "__main__": fit(sys.argv[2], len(sys.argv) > 3) if sys.argv[1] == "fit" else test() if sys.argv[1] == "test" else show(pd.read_pickle(f"{E.D}/v8_test.pkl"))
