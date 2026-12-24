# fifteenth search, for the app: the app works out its book's own past risk from the last 60 days it replays, from no positions; the tested run remembers everything (half-life 30 days). What does the shorter memory cost?
# usage: UNI=all [DATA=data/new] z64.py early|dry|test DAYS ...      (days of the book's own past that count; 0: all, as tested)
import os, sys, time, inspect; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, second_trade as ST, rounds.z33 as Z, rounds.z36 as Y, rounds.z41 as T, rounds.z58 as Z58
KEEP = 0
@nb.njit(cache=True)
def tail_sd(x, n, m, hl, least):      # the spread of the last m of x[:n] that are known, weighed by age, unbiased as pandas' ewm(...).std()
    s = 0.; s2 = 0.; sx = 0.; sxx = 0.; c = 0
    for i in range(max(0, n - m), n):
        if x[i] == x[i]: a = .5 ** ((n - 1 - i) / hl); s += a; s2 += a * a; sx += a * x[i]; sxx += a * x[i] * x[i]; c += 1
    if c < least: return np.nan
    v = sxx / s - (sx / s) ** 2; d = s * s - s2; return (max(v, 0.) * s * s / d) ** .5 if d > 0 else np.nan
src = inspect.getsource(Y.joint.py_func)      # z36.joint, its own past cut off after `keep` steps of 4 hours
a, b = "            if x2 == x2: E2._ewm(st, x2, al)\n", "v = E2._sd(st, 120) * ann"; assert src.count(a) == src.count(b) == 1 and src.count("days, b, first=0.):") == 1
src = src.replace("@nb.njit(cache=True)\n", "").replace("def joint(", "def joint_cut(").replace("days, b, first=0.):", "days, b, first, keep):").replace(a, "            hist[nh] = x2; nh += 1\n").replace(b, "v = tail_sd(hist, nh, keep, 6. * days, 120) * ann").replace("st = np.zeros(6);", "st = np.zeros(6); hist = np.full(T // 4 + 2, np.nan); nh = 0;")
exec(src); joint_cut = nb.njit(joint_cut); plain_joint, plain_scale = Y.joint, E2.scale
def scale(G, W, target=.4, hl=30):      # engine2.scale the same way
    if not KEEP: return plain_scale(G, W, target, hl)
    x = (W * (G["r"] - G["pay"])).sum(1); on = np.abs(W).sum(1) > 0; J = (len(x) - 3) // 4; f = lambda y: y[3:3 + 4 * J].reshape(J, 4); y = np.where(f(on).any(1), f(x).sum(1), np.nan); v = np.full(J, np.nan)
    for j in range(2, J): v[j] = tail_sd(y, j - 1, 6 * KEEP, hl * 6., 120)
    k = pd.Series(target / (v * (365 * 6) ** .5)).fillna(0).clip(upper=1e3).values; o = np.zeros(len(x)); o[3:3 + 4 * J] = np.repeat(k, 4); o[3 + 4 * J:] = k[-1]; return o
if __name__ == "__main__":
    t0 = time.time(); sys_argv = sys.argv; Z58.DRY = sys.argv[1] != "test"; X = Z.load({"early": 1, "dry": 2, "test": 3}[sys.argv[1]]); G = X["G"]; p = Z.forecast(X, T.FROZEN["mix"]); W0 = None; E2.scale = scale
    for d in map(int, sys.argv[2:]):
        KEEP = d; Y.joint = (lambda *q: joint_cut(*q, 6 * d)) if d else plain_joint; W = np.nan_to_num(Y.trade(X, p, **T.FROZEN["set"])); W0 = W if W0 is None else W0; a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[q]))) for q in "AB"); ratio = np.abs(W[a:b]).sum(1) / np.abs(W0[a:b]).sum(1)
        for r in ("limit", "2 bps through"): net, _, _ = L.run(G, W, *X["P"][r], .2, 1); Z58.say(f"{d or 'all'} days, {r}", E2.day(G, net, X["A"], X["B"]))
        print(f"    positions against the first: {np.nanmean(ratio):.3f} on average, {np.nanpercentile(ratio, 5):.2f} to {np.nanpercentile(ratio, 95):.2f}", round(time.time() - t0), "s", flush=True)
