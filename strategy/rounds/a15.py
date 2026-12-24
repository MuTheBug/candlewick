# sixteenth search: a step that cannot run away. As a11.py's online learning, but (1) the error all coins of an hour share is left out (what is traded is the difference between coins; `common` of it is kept), and (2) no hour's lesson may move the forecasts of its own coins by more than `cap` of their errors: with outcomes that come h + 2 hours late a loop overshoots when it corrects too much at a time, whatever the number of coins and however many of them share a leaf.
# usage: UNI=all a15.py look NAME H ETA:CAP:COMMON[:PULL],...     (leaves from a11.py leaves)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, second_fit as SF, rounds.z10 as Z10, rounds.a11 as A11
@nb.njit(cache=True)
def online(L, ti, y, ok, v0, eta, cap, common, back, h, start, every, rho, now=False):      # L [tree, row]; rows in the order of the hours; learns from the rows of hours t with (t + 1) % every == 0, h + 2 hours later; back: share of the way back to v0 every hour; rho: how far each lesson would have moved the forecasts it is about, as a share of their errors; now: the errors are those the leaves would make as they are by now, not those of the forecasts as they were made (the app: nothing to keep but the leaves)
    n = L.shape[1]; T = L.shape[0]; K = v0.shape[1]; v = v0.copy(); f = np.zeros(n); a = start; j = start; last = ti[start]; G = np.zeros((T, K)); e = np.zeros(4096); u = np.zeros(4096); m = 0
    while a < n:
        b = a
        while b < n and ti[b] == ti[a]: b += 1
        while j < a and ti[j] + h + 2 <= ti[a]:      # one hour's lesson
            q = j
            while q < a and ti[q] == ti[j]: q += 1
            if (ti[j] + 1) % every == 0:
                for i in range(j, q):      # what the errors are measured against; f itself stays: it is what was known at the time
                    u[i - j] = f[i]
                    if now:
                        z = 0.
                        for t in range(T): z += v[t, L[t, i]]
                        u[i - j] = z
                c = 0; s = 0.
                for i in range(j, q):
                    if ok[i]: s += y[i] - u[i - j]; c += 1
                if c > 9:
                    s = (1 - common) * s / c; ee = 0.
                    for i in range(j, q): e[i - j] = y[i] - u[i - j] - s if ok[i] else 0.; ee += e[i - j] ** 2
                    G[:] = 0.
                    for t in range(T):
                        for i in range(j, q): G[t, L[t, i]] += e[i - j]
                    r = 0.
                    for t in range(T):
                        for k in range(K): r += G[t, k] ** 2      # = sum over the rows of e x what the sums would add to their forecasts
                    r *= eta / max(ee, 1e-12); rho[m] = r; m += 1; g = eta * min(1., cap / max(r, 1e-12))
                    for t in range(T):
                        for k in range(K): v[t, k] += g * G[t, k]
            j = q
        if back > 0:
            g = 1 - (1 - back) ** (ti[a] - last)
            for t in range(T):
                for k in range(K): v[t, k] += g * (v0[t, k] - v[t, k])
        last = ti[a]
        for i in range(a, b):
            z = 0.
            for t in range(T): z += v[t, L[t, i]]
            f[i] = z
        a = b
    return f, m
def look(nm, h, ways, yr):
    z = np.load(f"{A11.OUT}/leaf_{nm}{h}_{yr}.npz"); q, L, v, y = z["ti"], np.ascontiguousarray(z["L"].T), z["v"], np.nan_to_num(z["y"].astype(np.float64)); fine = np.isfinite(z["y"]); s = SF.row(f"{yr}-01-01"); g = int(np.searchsorted(q, s)); now = q >= s; H1 = q < SF.row(f"{yr}-07-01"); Y = {k: z[f"y{k}"] for k in (4, 12, 24)}; R = {}; O = {"of January": z["old"], "anew every month": z["fresh"]}; X = {}
    for w in ways:
        eta, cap, common, pull = (float(x) for x in (w + ":0").split(":")[:4]); rho = np.zeros(4000); f, m = online(L, q, y, fine, v, eta, cap or 1e9, common, 1 / (pull * 730) if pull else 0., h, g, 1, rho); O[w] = f; X[w] = np.quantile(rho[:m], (.5, .95, 1.))
    for k, p in O.items(): R[k, yr] = [A11.worth(q[now & g_], p[now & g_], Y[hh][now & g_]) for hh in Y for g_ in (H1, ~H1)], X.get(k)
    return R
if __name__ == "__main__":
    t = time.time(); from multiprocessing import get_context; YR = (2022, 2023, 2024); nm, h, ways = sys.argv[2], int(sys.argv[3]), sys.argv[4].split(",")
    with get_context("fork").Pool(3) as P: R = dict(kv for r in P.starmap(look, [(nm, h, ways, yr) for yr in YR]) for kv in r.items())
    print(f"{nm} {h} h: worth over 4, 12, 24 hours (January to June / July to December) | the year's mean over 12 | a lesson moves its own forecasts by: half, 95%, most")
    for k in ["of January", "anew every month"] + ways: print(f"{k:18s} " + " | ".join(f"{yr}: " + " ".join(f"{R[k, yr][0][2 * j]:.4f}/{R[k, yr][0][2 * j + 1]:.4f}" for j in range(3)) for yr in YR) + f" | mean " + " ".join(f"{np.mean([R[k, yr][0][2 * j + i] for yr in YR for i in (0, 1)]):.4f}" for j in range(3)) + ("" if R[k, 2022][1] is None else " | " + "; ".join("%.2f %.2f %.2f" % tuple(R[k, yr][1]) for yr in YR)), flush=True)
    print(round(time.time() - t), "s")
