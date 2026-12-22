# tenth search, building (2021-07..2023-12): one model variant, scored with four fixed ways to trade it. usage: v5.py NAME H [back=..] [every=..] [ranks=1] [trees=..] [any LightGBM setting]
import sys, time, os, numpy as np, pandas as pd, relearn as RL, old as O
from rounds.v2 import table
END = os.environ.get("END", "2024-01-01"); FIRST = os.environ.get("FIRST", "2021-07-01")
def data(end=END): z = np.load(f"{RL.D}/relearn_{end}.npz", allow_pickle=True); return {k: z[k] for k in z.files}
def daily(p, H): return p * (H / 24) ** .5 / (H / 24)      # the prediction as a return over a day, in units of a day's volatility
def judge(nm, p, Z, kaps=((0., 1.), (0., 2.), (1., .5), (1., 1.))):
    import rounds.v3 as V3, rounds.v4 as V4; V3.G or V3.grid(END); S = []
    for sm, kap in kaps:
        w = V4.run(p, Z, kap, sm); r = []
        for m in (1., 2.): s = V4.M.sim(V3.G, w, mult=m); d = (1 + pd.Series(s["net"], V3.G["t"])).resample("D", closed="left").prod() - 1; r.append(d[FIRST:END][:-1])
        yr = [O.sr(r[0][str(y)]) for y in sorted(set(r[0].index.year))]; e = np.cumprod(1 + r[0].values); S.append((O.sr(r[0]), O.sr(r[1]), e[-1] ** (30.4375 / len(e)) - 1, (e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min(), *yr))
    S = np.array(S); m = S.mean(0); print(f"{nm:30s} mean of {len(kaps)} ways to trade: SR {m[0]:.2f}, 2x costs {m[1]:.2f}, {m[2]:+.1%}/mo, fall {m[3]:.0%}, by year {' '.join(f'{v:+.1f}' for v in m[4:])} | each: {' '.join(f'{v:.2f}' for v in S[:, 0])}", flush=True); return S
if __name__ == "__main__":
    nm, H = sys.argv[1], int(sys.argv[2]); par = {a.split("=")[0]: float(a.split("=")[1]) if "." in a else int(a.split("=")[1]) if a.split("=")[1].lstrip("-").isdigit() else a.split("=")[1] for a in sys.argv[3:]}; back, every, trees, rk = par.pop("back", None), par.pop("every", 3), par.pop("trees", 200), par.pop("ranks", 0); Z = data(); t = time.time()
    if rk: keep = [i for i, n in enumerate(Z["names"]) if not str(n).startswith("market") and n not in ("hour", "weekday", "herd", "share rising 720h")]; g = pd.DataFrame(Z["X"][:, keep]).groupby(Z["ti"]).rank(pct=True).values.astype(np.float32); Z["X"] = np.hstack([Z["X"], g]) if rk == 1 else np.hstack([g, np.delete(Z["X"], keep, 1)])
    p = RL.walk(Z, H, FIRST, END, back, every, trees, 1, {"num_threads": 1, **par}); np.save(f"{RL.D}/v5_{nm}.npy", daily(p, H).astype(np.float32)); ic = pd.Series(RL.zr(p, Z["ti"]) * RL.zr(Z["y24_1"] / Z["vol"], Z["ti"])).groupby(Z["ti"]).mean() * 3; s = int(time.time() - t); judge(f"{nm} ({s} s, IC {ic.mean():.3f})", daily(p, H), Z)
