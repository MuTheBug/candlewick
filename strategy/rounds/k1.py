# twenty-third search (PROTOCOL23.md, item 1): forecasts made a few minutes before the full hour. The same models read the same 211 readings as at that full hour, but from hours that end a little sooner: MARK minutes after the full hour before (58: two minutes early), prices from the minutes of data/lim, turnover from the five minutes of data/m5. Time of day, funding, premium, open interest and accounts are those of the full hour: two minutes before it they are known but for the last digit (the app reads the last two an hour late anyway).
# usage: UNI=all k1.py panels MARK,MARK,.. (hourly candles that end there -> /dev/shm/k1/p_MARK.npz) | [DATA=data/new END=2026-12-22] k1.py make MARK FIRST LAST (-> /dev/shm/k1/<END>_<MARK>_<month>.npz, one a month: runs side by side share the work and go on where they stopped)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, tails as TL
OUT = "/dev/shm/k1"; DATA = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "data"); FROM, TO = pd.Timestamp("2020-10-01"), pd.Timestamp(os.environ.get("TO", "2025-01-01"))
FQ = 36      # where the turnover of the five minutes stands in a row of data/m5 (closes, highs, lows, turnover: twelve each)
def _coin(a):      # one coin: close, high, low, turnover of the hours that end so many minutes later than the full ones; row 0 ends at FROM + 1 hour + MARK minutes
    s, marks = a; n = int((TO - FROM).total_seconds() // 3600); X = np.full(((n + 1) * 60, 3), np.nan, np.float32); Q = np.full((n + 1, 12), np.nan, np.float32); C5 = np.full((n + 1, 36), np.nan, np.float32)
    for m in pd.period_range(FROM, TO, freq="M"):
        h0 = int((m.start_time - FROM).total_seconds() // 3600); f = f"{DATA}/lim/{s}_{m}.npz"; g = f"{DATA}/m5/{s}_{m}.npy"
        if os.path.exists(f): x = np.load(f)["x"].reshape(-1, 3); k = min(len(x), len(X) - h0 * 60); (X.__setitem__(slice(h0 * 60, h0 * 60 + k), x[:k]) if k > 0 else None)
        if os.path.exists(g): x = np.load(g, mmap_mode="r"); k = min(len(x), n + 1 - h0); (Q.__setitem__(slice(h0, h0 + k), x[:k, FQ:FQ + 12]), C5.__setitem__(slice(h0, h0 + k), x[:k, :36])) if k > 0 else None
    c = pd.Series(X[:, 2]).ffill(limit=360).values; o = {}
    for ph in marks:
        g, r = divmod(ph, 5); lo = np.arange(n) * 60 + ph; C = c[lo + 59]; seg = lambda v, how, pad: how(np.where(np.isfinite(v), v, pad)[ph:ph + n * 60].reshape(n, 60), 1); H, L = seg(X[:, 0], np.max, -np.inf), seg(X[:, 1], np.min, np.inf); H = np.where(np.isfinite(H), H, C); L = np.where(np.isfinite(L), L, C); has = np.isfinite(X[ph:ph + n * 60, 2].reshape(n, 60)).any(1)
        C = np.where(has | np.isfinite(C), C, np.nan); old = ~has & ~np.isfinite(C); c5 = C5[1:, g - 1]; h5 = np.fmax.reduce(np.hstack([C5[:-1, 12 + g:24], C5[1:, 12:12 + g]]), 1); l5 = np.fmin.reduce(np.hstack([C5[:-1, 24 + g:36], C5[1:, 24:24 + g]]), 1); C = np.where(old, c5, C); H = np.where(old, np.where(np.isfinite(h5), h5, c5), H); L = np.where(old, np.where(np.isfinite(l5), l5, c5), L)      # no minutes kept: the last whole five minutes before the mark
        q = np.nan_to_num(Q); V = q[:-1, g:].sum(1) + q[1:, :g].sum(1) + r / 5 * (q[1:, g] - q[:-1, g] if g < 12 else 0.); ok = np.isfinite(C) & np.isfinite(Q[:-1]).any(1); o[ph] = np.stack([np.where(ok, C, np.nan), np.where(ok, H, np.nan), np.where(ok, L, np.nan), np.where(ok, V, np.nan)], 1).astype(np.float32)
    return s, o
def panels(marks):
    from multiprocessing import get_context
    S = sorted({f[:-12] for f in os.listdir(f"{DATA}/m5") if f.endswith(".npy")}); n = int((TO - FROM).total_seconds() // 3600); P = {m: np.lib.format.open_memmap(f"{OUT}/p_{m}.npy", "w+", np.float32, (4, n, len(S))) for m in marks}; at = {s: i for i, s in enumerate(S)}
    with get_context("fork").Pool(4) as Q:
        for s, o in Q.imap_unordered(_coin, [(s, marks) for s in S], chunksize=8):
            for m in marks: P[m][:, :, at[s]] = o[m].T
    np.save(f"{OUT}/syms.npy", np.array(S)); print(len(S), "coins", {m: round(float(np.isfinite(P[m][0]).mean()), 3) for m in marks})
def shifted(W, ph):      # the window of the app with every hour ending 60 - ph minutes sooner; row i keeps its number and all that is not a candle
    import appengine3 as A3
    S = np.load(f"{OUT}/syms.npy"); at = {s: i for i, s in enumerate(S)}; P = np.load(f"{OUT}/p_{ph}.npy", mmap_mode="r"); n, N = W["raw"].shape; d = int((TL.T0 + pd.Timedelta(hours=int(W["first"])) - FROM).total_seconds() // 3600) - 1; lo, hi = max(d, 0), min(d + n, P.shape[1]); j = np.array([at.get(s, -1) for s in W["syms"]]); w = np.where(j >= 0)[0]; X = np.asarray(P[:, lo:hi])[:, :, j[w]]; o = {k: np.array(W[k]) for k in ("raw", "h", "l", "qv")}; ok = np.isfinite(X[0]); r = np.arange(lo - d, hi - d)
    for k, x in zip(("raw", "h", "l", "qv"), X): z = o[k][np.ix_(r, w)]; z[ok] = (x * np.float32(TL.LIQ) if k == "qv" else x)[ok]; o[k][np.ix_(r, w)] = z
    W = {**W, **o, "live": np.isfinite(o["raw"])}; W["share"] = ok.sum() / max(np.isfinite(o["raw"][r]).sum(), 1); return A3.ready(W)
if __name__ == "__main__":
    t = time.time(); os.makedirs(OUT, exist_ok=True)
    if sys.argv[1] == "panels": panels([int(x) for x in sys.argv[2].split(",")]); print(round(time.time() - t), "s"); sys.exit()
    import relearn as RL, appengine3 as A3, second_fit as SF, rounds.w4 as W4, rounds.a5 as A5
    ph, first, last = int(sys.argv[2]), sys.argv[3], sys.argv[4]; END = A5.END; G = TL.load(END, *TL.UNIS["all"]); pr = RL.premium(G); crowd = W4.crowd_data(G); print("read", round(time.time() - t), "s", flush=True)
    for a, b in zip(d := list(pd.date_range(first, last, freq="MS")), d[1:]):
        f = f"{OUT}/{END}_{ph:02d}_{a:%Y-%m}.npz"
        if os.path.exists(f) or os.path.exists(f + ".now"): continue
        open(f + ".now", "w").close(); i = min(SF.row(b), len(G["c"]) - 2); W = A3.window(G, pr, crowd, i, days=A3.DAYS + (b - a).days); W = shifted(W, ph) if ph else W; s = np.arange(SF.row(a), i) - W["first"]; X, names, hi, ci = A3.readings(W, s); p = A5.predict(A5.models(a), X, hi); o = np.full((len(s), len(W["syms"])), np.nan, np.float32); o[hi - s[0], ci] = p; np.savez(f, p=o, syms=W["syms"], first=W["first"] + s[0], c=W["raw"][s].astype(np.float32)); os.remove(f + ".now"); print(f"{a:%Y-%m}", o.shape, "hours with minutes", round(W.get("share", 1.), 3), round(time.time() - t), "s", flush=True)
