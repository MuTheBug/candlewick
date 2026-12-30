# twenty-third search (PROTOCOL23.md, item 1): the app has whole hours and, two minutes before the full hour, one candle that is not finished; the test shifts all hours instead. Do both give the same forecasts?
# usage: UNI=all DATA=data/new END=2026-12-22 k8.py ON MARK N [SEED [fast]]      (fast: only the unfinished candle; N hours drawn at random from the year ON; models of that January as they had learned by then: rounds/k7.py states ON)
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, tails as TL, relearn as RL, second_fit as SF, appengine3 as A3, rounds.w4 as W4, rounds.k1 as K1, rounds.k7 as K7
def unfinished(W, t, mark):      # the last hour of the window as it looks at the mark
    W = {**W, **{k: np.array(W[k]) for k in ("raw", "h", "l", "qv")}}; at = pd.Timestamp(TL.T0) + pd.Timedelta(hours=int(t)); m = at.strftime("%Y-%m"); j = (at.day - 1) * 24 + at.hour; g, r = divmod(mark, 5); done = 0
    for i, s in enumerate(W["syms"]):
        f, q = f"{K1.DATA}/lim/{s}_{m}.npz", f"{K1.DATA}/m5/{s}_{m}.npy"
        if not (np.isfinite(W["raw"][-1, i]) and os.path.exists(f) and os.path.exists(q)): continue
        x = np.load(f)["x"].reshape(-1, 3)[j * 60:j * 60 + mark]; v = np.nan_to_num(np.asarray(np.load(q, mmap_mode="r")[j, K1.FQ:K1.FQ + 12])); c = x[np.isfinite(x[:, 2]), 2]
        if not len(c): continue
        W["raw"][-1, i], W["h"][-1, i], W["l"][-1, i], W["qv"][-1, i] = c[-1], np.nanmax(x[:, 0]), np.nanmin(x[:, 1]), (v[:g].sum() + r / 5 * v[g - 1]) * TL.LIQ; done += 1
    return A3.ready(W), done
if __name__ == "__main__":
    t0 = time.time(); on, mark, n = ARGS[0], int(ARGS[1]), int(ARGS[2]); yr, last = K7.years(on); G = TL.load(K7.A13.END, *TL.UNIS["all"]); pr = RL.premium(G); crowd = W4.crowd_data(G); print("read", round(time.time() - t0), "s", flush=True); a, b = SF.row(f"{yr}-01-02"), min(SF.row(f"{last + 1}-01-01"), len(G["c"]) - 30); T = np.sort(np.random.default_rng(int(ARGS[3]) if len(ARGS) > 3 else 0).choice(np.arange(a, b), n, replace=False)); KEEP = f"{K1.OUT}/k8_{on}_{mark}{'_' + ARGS[3] if len(ARGS) > 3 else ''}.pkl"; R = [pd.read_pickle(KEEP)] if os.path.exists(KEEP) else []; T = T[~np.isin(T, R[0].t.unique())] if R else T
    for t in T:
        W = A3.window(G, pr, crowd, int(t), days=A3.DAYS); one = {}
        for k in ("unfinished",) if "fast" in ARGS else ("whole", "unfinished"):
            V, done = (W, 0) if k == "whole" else unfinished(W, t, mark); X, names, hi, ci = A3.readings(V, np.array([V["n"] - 2, V["n"] - 1])); K1.older(X, names, hi, ci) if k != "whole" else None; w = hi == V["n"] - 1; one[k] = pd.Series(K7.forecast(on, X[w].astype(np.float32), hi[w] + V["first"], np.full(w.sum(), t - (k != "whole"))), V["syms"][ci[w]])
        f = f"{K1.OUT}/L{K7.A13.END}_{mark:02d}_{pd.Timestamp(TL.T0) + pd.Timedelta(hours=int(t)):%Y-%m}.npz"
        if os.path.exists(f): z = np.load(f, allow_pickle=True); q = int(t) - int(z["first"]); one["shifted"] = pd.Series(z["p"][q], z["syms"]) if 0 <= q < len(z["p"]) else pd.Series(dtype=float)
        d = pd.DataFrame(one); d["t"] = t; d["s"] = d.index; R.append(d); pd.concat(R).to_pickle(KEEP); x = d.dropna(); print(pd.Timestamp(TL.T0) + pd.Timedelta(hours=int(t) + 1), len(x), "coins, unfinished candles", done, "| likeness: " + ", ".join(f"{p} and {q} {x[p].corr(x[q]):.4f}" for p, q in (("unfinished", "shifted"), ("unfinished", "whole"), ("shifted", "whole")) if p in x and q in x), round(time.time() - t0), "s", flush=True)
    d = pd.concat(R).dropna(); print(len(d), "forecasts together: " + ", ".join(f"{p} and {q} {d[p].corr(d[q]):.4f} (width {d[p].std() / d[q].std():.3f})" for p, q in (("unfinished", "shifted"), ("unfinished", "whole"), ("shifted", "whole")) if p in d and q in d))
