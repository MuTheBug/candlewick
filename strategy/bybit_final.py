"""usage: bybit_final.py valid | holdout.  valid never loads 2025+."""
import json, sys
from concurrent.futures import ProcessPoolExecutor
import numpy as np
import engine as E, signals as S, live as V, final as F, bybit_search as B
def job(a):
    end, c = a
    if B.L is None: B.init(end)
    return B.build(c)
def combine(end, cfgs, ex):
    Ws = list(ex.map(job, [(end, c) for c in cfgs], chunksize=4)); return sum(Ws) / len(Ws)
def old_no_taker():   # the earlier 50 configs with the taker factor switched off
    M = {"k": "k", "L": "L"}; out = []
    for c in F.cfgs()["frozen"]:
        d = {k: c[k] for k in ("n", "q", "smooth", "min_age", "neutral", "a_trend", "n_trend", "lbs", "short")}
        for f, (a, _) in B.FACT.items(): d["w_" + f] = c.get("w_" + f, 0); d["p_" + f] = c.get(f"{a}_{f}", 0)
        out.append(d)
    return out
def show(P, tag, W, splits, **k):
    o = []; s = E.simulate(P, W, band=.2, **k)
    for sp in splits:
        x = s["net"][E.mask(P, sp)]; st = E.stats(x); o.append(f"{sp} SR {st['sharpe']:.2f} CAGR {st['cagr']:.0%} DD {st['mdd']:.0%} worst day {x.min():.1%}")
    print(f"{tag:30s}", " | ".join(o), flush=True); return s
if __name__ == "__main__":
    mode = sys.argv[1]; end = E.SPLITS["valid"][1] if mode == "valid" else None; sp = ("train", "valid") if mode == "valid" else ("holdout",)
    new = json.load(open("bybit_configs.json"))["frozen"]; B.init(end); f = F.FROZEN
    fin = lambda W0, vt: S.vol_target(B.L, W0, V.net(B.L, W0), vt, max_gross=f["max_gross"], max_w=f["max_w"], max_short=f["max_short"])
    with ProcessPoolExecutor(4, initializer=B.init, initargs=(end,)) as ex:
        if mode == "valid":
            a, b = combine(end, new, ex), combine(end, old_no_taker(), ex)
            for tag, W0 in (("new search", a), ("old configs, taker off", b), ("both averaged", (a + b) / 2)): show(B.P, tag, fin(W0, f["vt"]), sp)
        else:
            pick = sys.argv[2]; a = combine(end, new, ex) if pick != "old" else 0; b = combine(end, old_no_taker(), ex) if pick != "new" else 0
            W0 = a if pick == "new" else b if pick == "old" else (a + b) / 2; np.savez_compressed(f"{E.D}/bybit_w0.npz", W0=W0); W = fin(W0, f["vt"])
            s = show(B.P, pick, W, tuple(E.SPLITS)); show(B.P, pick + " 2x costs", W, sp, cost_mult=2)
            y = B.P["dates"].year; [print(k, {q: round(float(v), 2) for q, v in E.stats(s["net"][E.mask(B.P, "holdout") & (y == k)]).items()}) for k in (2025, 2026)]
