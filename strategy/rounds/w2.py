# eleventh search, step 1: the same 51 inputs at every full hour, learning from the price two minutes later. usage: w2.py matrix END | w2.py fit NAME H [key=value ...]
import sys, os, time, numpy as np, pandas as pd, tails as TL, relearn as RL, engine2 as E2
D = TL.D; HS = (4, 8, 12, 24, 48); A, B = "2021-07-01", "2024-01-01"
def ahead(pf, fund, H):      # holding from the fill at row t to the fill at row t + H, funding paid
    n = len(pf); y = np.full(pf.shape, np.nan, np.float32); f = np.vstack([np.zeros((1, pf.shape[1])), np.cumsum(fund, 0, dtype=np.float64)]); y[:n - H] = pf[H:] / pf[:n - H] - 1 - (f[H + 1:n + 1] - f[1:n - H + 1]); y[n - 1 - H:] = np.nan; return y
def matrix(end):
    G = TL.base(E2.load(end)); n = G["n"]; X, names, hi, ci, be = RL.inputs(G, RL.premium(G), np.arange(n)); np.save(f"{D}/w2_{end}{E2.TAG}_X.npy", X); print("inputs", X.shape, flush=True); del X
    m2 = np.array(E2.minutes(G, ["m2"])["m2"]); c = pd.DataFrame(G["c"]).ffill(limit=72).values; pf = np.full(c.shape, np.nan, np.float64); pf[:-1] = np.where(np.isfinite(m2[1:]), m2[1:], c[:-1]); pf = np.where(np.isfinite(c), pf, np.nan); U = G["U"]; Y = {}
    for H in HS: y = ahead(pf, G["fund"], H); mk = np.nanmean(np.where(U, y, np.nan), 1); Y[f"y{H}"] = (y - np.nan_to_num(be, nan=1.) * mk[:, None])[hi, ci].astype(np.float32)
    np.savez(f"{D}/w2_{end}{E2.TAG}.npz", names=np.array(names), ti=hi.astype(np.int32), ci=ci.astype(np.int32), syms=G["syms"], vol=G["vol"][hi, ci], cost=G["cost"][hi, ci], **Y)
def table(end=B): z = np.load(f"{D}/w2_{end}{E2.TAG}.npz", allow_pickle=True); return {k: z[k] for k in z.files}
def walk(Z, X, H, first=A, last=B, every=3, trees=200, par={}, rows=None, y=None, w=None, gap=2):      # rows: which hours it learns from (default: 00:00, 04:00, ...); it forecasts every hour
    import lightgbm as lgb
    ti = Z["ti"]; y = np.clip(Z[f"y{H}"] / (Z["vol"] * H ** .5), -4, 4) if y is None else y; rows = (ti + 1) % 4 == 0 if rows is None else rows; out = np.full(len(ti), np.nan, np.float32); hr = lambda d: int((d - TL.T0).total_seconds() // 3600) - 1; days = pd.date_range(first, last, freq=f"{every}MS"); days = days[days < pd.Timestamp(last)]
    for d in days:
        s, e = hr(d), hr(min(d + pd.DateOffset(months=every), pd.Timestamp(last))); e = 10 ** 9 if d == days[-1] else e; tr = np.where((ti < s - H - gap) & rows & np.isfinite(y))[0]; te = np.where((ti >= s) & (ti < e))[0]
        if len(te) and len(tr) > 2e4: b = lgb.train({**RL.P0, "num_threads": 1, **par}, lgb.Dataset(X[tr], y[tr], weight=None if w is None else w[tr], free_raw_data=True), trees); out[te] = b.predict(X[te], num_threads=1)
    return out
def daily(p, H): return (p * (H / 24) ** .5 / (H / 24)).astype(np.float32)
def ic(Z, p, H=24): ti = Z["ti"]; k = np.isfinite(p) & np.isfinite(Z[f"y{H}"]); return (pd.Series(RL.zr(p[k], ti[k]) * RL.zr((Z[f"y{H}"] / Z["vol"])[k], ti[k])).groupby(ti[k]).mean() * 3).mean()
if __name__ == "__main__":
    t = time.time()
    if sys.argv[1] == "matrix": matrix(sys.argv[2]); print(round(time.time() - t), "s")
    else: nm, H = sys.argv[2], int(sys.argv[3]); par = {a.split("=")[0]: float(a.split("=")[1]) if "." in a else int(a.split("=")[1]) for a in sys.argv[4:]}; trees = par.pop("trees", 200); Z = table(); X = np.load(f"{D}/w2_{B}_X.npy", mmap_mode="r"); p = walk(Z, X, H, trees=trees, par=par); np.save(f"{D}/w2_{nm}.npy", daily(p, H)); print(nm, "IC over 4, 12, 24 h:", " ".join(f"{ic(Z, p, h):.4f}" for h in (4, 12, 24)), round(time.time() - t), "s", flush=True)
