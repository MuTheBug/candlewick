# sixteenth search: forecasts between the full hours. The same monthly models read the same 211 readings, made from hours that end PHASE minutes after the full hour (5-minute prices and turnover of data/m5); funding, premium, open interest and accounts as published at the full hour before.
# usage: UNI=all [DATA=data/new END=2026-12-22] a5.py PHASE FIRST LAST      -> data/a5/<END>_<PHASE>_<month>.npz (one a month, so that several can run side by side and go on where they stopped)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, tails as TL, relearn as RL, appengine3 as A3, fetch_minutes as FM, second_fit as SF, rounds.w4 as W4, rounds.z10 as Z10, rounds.z43 as Z43
END, D = Z10.END, SF.D; OUT = f"{D}/a5"; NETS = ["qmplace_net0", "qmplace_net1", "qmplace_net2", "qmplace_net3"] if END == "2024-01-01" else ["qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3"]; HO = (8, 12, 24)
def shifted(W, ph, m5=f"{D}/m5"):      # the window's hours ending ph minutes later; where a coin's month has no minutes, its full hours stay
    if not ph: return W
    n, N = W["raw"].shape; a = W["first"]; g = ph // 5; ix = {k: [FM.FIELDS.index(f"{k}{m}") for m in range(5, 61, 5)] for k in "chlq"}; t0 = TL.T0 + pd.Timedelta(hours=a); t1 = TL.T0 + pd.Timedelta(hours=a + n); X = np.full((n + 1, 48), np.nan, np.float32); o = {k: np.array(W[k]) for k in ("raw", "h", "l", "qv")}; got = 0
    for j, s in enumerate(W["syms"]):
        X[:] = np.nan
        for m in pd.period_range(t0, t1, freq="M"):
            f = f"{m5}/{s}_{m}.npy"
            if not os.path.exists(f): continue
            x = np.load(f, mmap_mode="r"); h0 = int((m.start_time - t0).total_seconds() // 3600); lo, hi = max(h0, 0), min(h0 + len(x), n + 1)
            if hi > lo: X[lo:hi] = x[lo - h0:hi - h0][:, ix["c"] + ix["h"] + ix["l"] + ix["q"]]
        c, h, l, q = X[:, :12], X[:, 12:24], X[:, 24:36], X[:, 36:]; C = c[1:, g - 1]; ok = np.isfinite(C) & np.isfinite(c[:-1, -1]); H = np.fmax.reduce(np.hstack([h[:-1, g:], h[1:, :g]]), 1); L = np.fmin.reduce(np.hstack([l[:-1, g:], l[1:, :g]]), 1); Q = (np.nan_to_num(q[:-1, g:]).sum(1) + np.nan_to_num(q[1:, :g]).sum(1)) * np.float32(TL.LIQ)
        o["raw"][ok, j] = C[ok]; o["h"][ok, j] = np.where(np.isfinite(H), H, C)[ok]; o["l"][ok, j] = np.where(np.isfinite(L), L, C)[ok]; o["qv"][ok, j] = Q[ok]; got += ok.sum()
    W = {**W, **o, "t": W["t"] + pd.Timedelta(minutes=ph), "live": np.isfinite(o["raw"])}; W["share"] = got / max(np.isfinite(o["raw"]).sum(), 1); return A3.ready(W)
def models(a):      # the models of the month that begins at a
    import lightgbm as lgb
    k = lambda n: f"{Z10.KEEP(n)}_{a.date()}"; return [(lgb.Booster(model_file=k(f"{n}_y{h}") + ".txt"), h) for n in ("qm", "qn") for h in (8, 12)], lgb.Booster(model_file=k("qj_x24") + ".txt"), [dict(np.load(k(n) + ".npz", allow_pickle=True)) for n in NETS]
def predict(M, X, hi):      # as learn3.predict, with the month's models as they were kept
    T, J, N = M; p = .5 * np.mean([SF.daily(m.predict(X, num_threads=1), h) for m, h in T], 0) + J.predict(X, num_threads=1); _, at, g, c = np.unique(hi, return_index=True, return_inverse=True, return_counts=True); same = N[0]["same"]; R = Z43.places(X[:, ~same].astype(np.float32), np.r_[at, len(hi)]); silu = lambda x: x / (1 + np.exp(-x)); q = 0.
    for n in N:
        assert (n["same"] == same).all(); Q = np.hstack([SF.bell(X[:, same], n["knots"]), R]); h = silu(Q @ n["a"] + n["ab"]); m = np.zeros((len(c), h.shape[1]), np.float32); np.add.at(m, g, h); o = (silu(np.hstack([h, (m / c[:, None].astype(np.float32))[g]]) @ n["b"] + n["bb"]) @ n["c"] + n["cb"]) * n["sd"]; q = q + np.mean([SF.daily(o[:, SF.HS.index(k)], k) for k in HO], 0) / len(N)
    return p + .5 * q
if __name__ == "__main__":
    t = time.time(); ph, first, last = int(sys.argv[1]), sys.argv[2], sys.argv[3]; os.makedirs(OUT, exist_ok=True); G = TL.load(END, *TL.UNIS["all"]); pr = RL.premium(G); crowd = W4.crowd_data(G); print("read", round(time.time() - t), "s", flush=True)
    for a, b in zip(d := list(pd.date_range(first, last, freq="MS")), d[1:]):
        f = f"{OUT}/{END}_{ph:02d}_{a:%Y-%m}.npz"
        if os.path.exists(f): continue
        i = min(SF.row(b), len(G["c"]) - 2); W = A3.window(G, pr, crowd, i, days=A3.DAYS + (b - a).days); W = shifted(W, ph); s = np.arange(SF.row(a), i) - W["first"]; s = s[s < W["n"] - (1 if ph else 0)]; X, names, hi, ci = A3.readings(W, s); p = predict(models(a), X, hi); o = np.full((len(s), len(W["syms"])), np.nan, np.float32); o[hi - s[0], ci] = p; np.savez(f, p=o, syms=W["syms"], first=W["first"] + s[0], c=W["raw"][s].astype(np.float32)); print(f"{a:%Y-%m}", o.shape, "hours with minutes", round(W.get("share", 1.), 3), round(time.time() - t), "s", flush=True)
