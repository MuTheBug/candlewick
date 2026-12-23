# fifteenth search: fast learners. One ridge regression on the readings' places among the coins, updated every day and forgetting the past with a half-life of days: alone, and on what the slow models got wrong.
# usage: UNI=all [DATA END] z31.py first MIX(a+b+...) [TO]      judged on the rows up to TO
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, second_fit as SF, rounds.z10 as Z10
END, D = Z10.END, SF.D; GR = ["base", "more", "more2-8760h"]
def learner(ti, X, y, hl, ridge, h, first, start=None, lag=2):      # X [row, reading] sorted by hour, y [row]; at each day's begin: weights from rows whose label has ended; -> forecasts of that day's rows from `first` on
    day = (ti + 1) // 24; p = X.shape[1]; A = np.zeros((p, p)); b = np.zeros(p); a = .5 ** (1 / hl); out = np.full(len(ti), np.nan, np.float32); d0 = day[0] if start is None else start; q = np.searchsorted(ti, (d0 * 24) - 1); B = None
    for d in range(d0, day[-1] + 1):
        e = np.searchsorted(ti, d * 24 - 1 - h - lag)      # rows whose label ended before the day began
        A *= a; b *= a
        if e > q: k = slice(q, e); g = np.isfinite(y[k]); x = X[k][g].astype(np.float32); A += x.T @ x; b += x.T @ y[k][g]; q = e
        if d * 24 - 1 < first: continue
        t = np.trace(A) / p
        if t <= 0: continue
        B = np.linalg.solve(A + ridge * t * np.eye(p), b); r = slice(np.searchsorted(ti, d * 24 - 1), np.searchsorted(ti, d * 24 + 23)); out[r] = X[r].astype(np.float32) @ B
    return out
def centre(ti, y): g = pd.Series(y).groupby(ti); return (y - g.transform("mean").values).astype(np.float32)
def _call(j): return _go(j)
if __name__ == "__main__":
    t0 = time.time(); Z, X_ = SF.table(END); P, N = Z10.inputs(GR, Z); ti = Z["ti"]; same, R = Z10.places(Z, P, N); R = np.nan_to_num(np.asarray(R, np.float32)); print("readings", R.shape, "from", R.min(), "to", R.max(), round(time.time() - t0), "s", flush=True); first = SF.row("2021-07-01" if END < "2025" else "2024-01-01"); last = SF.row(sys.argv[3]) if len(sys.argv) > 3 else 10 ** 9; ok = (ti >= first) & (ti < last)
    mix = np.mean([np.load(f"{D}/z10a_{END}_{n}.npy") for n in sys.argv[2].split("+")], 0); Z10.say("the slow models", Z, np.where(ok, mix, np.nan)); s = lambda n, p: Z10.say(n, Z, np.where(ok, p, np.nan))
    from multiprocessing import get_context
    Y = {h: centre(ti, np.where(np.isfinite(SF.label(Z, "y", h)), SF.label(Z, "y", h), np.nan)) for h in (12, 24)}
    J = [("alone", 12, hl, .1) for hl in (10, 20, 40, 80, 160, 640)] + [("alone", 24, hl, .1) for hl in (20, 80)] + [("rest", 12, hl, rg) for hl in (10, 20, 40, 80) for rg in (.1, 1.)]
    def go(j): kind, h, hl, rg = j; y = Y[h] if kind == "alone" else Y[h] - np.where(np.isfinite(mix), centre(ti, mix) / (24 / h) ** .5, np.nan); return j, SF.daily(learner(ti, R, y, hl, rg, h, first, None if kind == "alone" else int((first + 1) // 24)), h)
    globals()["_go"] = go
    with get_context("fork").Pool(3) as Q:
        for (kind, h, hl, rg), p in Q.imap(_call, J):
            if kind == "alone": s(f"alone {h} h, half-life {hl} d", p); s("   0.8 slow + 0.2 of it", mix + .25 * p)
            else: s(f"on the rest, {hl} d, ridge {rg:g}", mix + p); s("   half of it", mix + .5 * p)
    print(round(time.time() - t0), "s")
