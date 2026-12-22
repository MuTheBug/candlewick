# tenth search, for the app: is the app's version (200 days of candles, everything replayed at each decision) the tested one? 1) the whole test with full inputs but marks at the decision and 45+45 days of replay; 2) on sample dates, inputs and positions from 200 days against all of history. usage: x7.py run | sample SEED N
import sys, numpy as np, pandas as pd, tails as TL, relearn as RL, learn as L, appengine as A, engine as E, ml as M, rounds.v4 as V4, rounds.x5 as X5
from rounds.x3 import load, P, f1
def grid0(G):      # returns and funding from decision to decision (the app trades a minute after it), in place of an hour later
    c = G["c"].astype(float); r = np.zeros_like(c); r[:-1] = np.nan_to_num(c[1:] / c[:-1] - 1); n = G["T"] * 4; sy = list(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"]); F = np.nan_to_num(np.array(np.load(f"{E.D}/h_fund.npy", mmap_mode="r")[:n][:, [sy.index(s) for s in G["syms"]]], float)); f = np.vstack([np.zeros((1, F.shape[1])), np.cumsum(F, 0)]); k = 4 * (np.arange(G["T"]) + 1); return r, f[np.minimum(k + 5, n)] - f[np.minimum(k + 1, n)]
def everything(G, p, ts, bk):      # the app's replay with inputs from all of history
    z = np.load(f"{RL.D}/relearn_2026-12-02.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms", "vol")}; mu, U, vol = V4.mu_of(p, Z); r, pay = grid0(G); major = np.zeros(len(G["syms"]), bool); major[[G["btc"], G["eth"]]] = True; return X5.replay(mu, vol, (M.FEE + G["slip"]).astype(float), r, pay, U, bk.astype(float), major, ts, 45, 45, 1.5, 20., .4, .25, .05, 3., 6), mu
if __name__ == "__main__":
    G, mix, eng, bk = load("test"); a, b = P["test"]
    if sys.argv[1] == "run":
        from rounds.v7 import mixed, MIX
        ts = np.where((G["t"] >= a) & (G["t"] < b))[0]; (w, sc), _ = everything(G, mixed(MIX, "v8"), ts, bk); W = np.zeros_like(mix); W[ts] = w; W0 = W.copy(); full = X5.day(G, mix, a, b)
        for m in (1., 2.):
            x = X5.day(G, W, a, b, m); print(f"costs x{m:.0f}: as tested {f1(X5.day(G, mix, a, b, m))} | the app's way {f1(x)}"); [print(f"   {y}: {f1(x[y0:y1])}") for y, y0, y1 in (("2024", "2024-01-01", "2024-12-31"), ("2025-26", "2025-01-01", "2026-11-30"))]
        np.savez_compressed(f"{E.D}/x7_w.npz", W=W0)
    else:
        import lightgbm as lgb
        F = L.read(f"{E.D}/engine_model.bin"); f = f"{E.D}/x7_p.npy"
        try: p = np.load(f)
        except FileNotFoundError: X = np.load(f"{RL.D}/relearn_2026-12-02.npz", allow_pickle=True)["X"]; p = np.mean([lgb.Booster(model_file=f"{E.D}/learn_2026-12-02_{n}.txt").predict(X, num_threads=4) * (H / 24) ** .5 / (H / 24) for n, (H, _) in L.MODELS.items()], 0); np.save(f, p)
        ts = np.sort(np.random.default_rng(int(sys.argv[2])).choice(np.where((G["t"] >= a) & (G["t"] < b))[0], int(sys.argv[3]), replace=False)); (w, sc), mu = everything(G, p, ts, bk); H = TL.load("2026-12-02"); pr = RL.premium(H); full = {s: i for i, s in enumerate(G["syms"])}; col = np.array([full.get(s, -1) for s in H["syms"]]); o = []
        for q, t in enumerate(ts):
            i = 4 * t + 3; B = np.where(col >= 0, bk[t + 1 - A.HOURS // 4:t + 1][:, col], 0.); keep = H["U"][i + 1 - A.HOURS:i + 1].any(0) | (np.abs(B[-46 * 6:]) > 0).any(0); W = A.window(H, pr, i, keep); d = A.decide(W, F, B[:, keep]); c = col[keep]; y = np.zeros(len(G["syms"])); y[c] = d["weights"]; m0, m1 = mu[t][c], d["mu"][-1]; k = d["U"][-1]; o.append((np.corrcoef(m0[k], m1[k])[0, 1], np.abs(y - w[q]).sum(), np.abs(w[q]).sum(), np.corrcoef(y, w[q])[0, 1], d["engine_scale"] / sc[q, 0], d["scale"] / sc[q, 1], keep.sum()))
        o = np.array(o); print(pd.DataFrame(o, index=G["t"][ts], columns=["forecasts corr", "off by", "gross", "weights corr", "engine scale ratio", "scale ratio", "coins"]).round(3).to_string()); print("mean", o.mean(0).round(3))
