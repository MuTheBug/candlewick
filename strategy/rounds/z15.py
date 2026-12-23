# fourteenth search: a stop order at the exchange for every position, far away, against squeezes and crashes of single coins. Followed on 5-minute highs and lows. usage: UNI=all z15.py SET
import os, sys; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, numba as nb, limits as L, engine2 as E2, rounds.z1 as Z1, rounds.z11 as Z11, rounds.z14 as Z14
from rounds.z1 import A, B
H5, L5, C5 = ([f"{k}{m}" for m in range(5, 61, 5)] for k in "hlc")
def path(G):      # [12, hour, coin]: highs, lows, closes of the twelve 5-minute stretches after each decision hour (row t: the hour that starts when t has closed)
    M = E2.minutes(E2.load(B), H5 + L5 + C5); at = G["at"]; up = lambda x: np.vstack([np.asarray(x)[1:, at], np.full((1, len(at)), np.nan, np.float32)]); return [np.stack([up(M[k]) for k in K]) for K in (H5, L5, C5)]
@nb.njit(cache=True)
def follow(W, r, pay, pf, hi, lo, cl, cb, cs, xs, xl, vol, kv, rest, extra, band, a, b, step=4, look=1):      # xs, xl: how far above (below) the lowest (highest) price of the last `look` decisions since it was opened a short (long) is closed; kv: at least so many daily volatilities; rest: hours out after it; extra: what it pays beyond the stop, fee included
    N = W.shape[1]; cur = np.zeros(N); ref = np.zeros(N); born = np.zeros(N, np.int64); out = np.zeros(N, np.int64); net = np.zeros(b - a); hits = 0; paid = 0.
    for t in range(a, b):
        g = 0.; c = 0.; e = np.ones(N)
        for i in range(N):
            o = cur[i]; n = o
            if (t + 1) % step == 0:
                w = W[t, i]
                if w != w or t < out[i]: w = 0.
                if abs(w - o) > band * max(abs(w), 1e-9) or w == 0 or (w > 0) != (o > 0): n = w
                q = n - o; c += q * cb[t, i] if q > 0 else -q * cs[t, i]; 
                if n != 0 and (o == 0 or (o > 0) != (n > 0)): born[i] = t
                ref[i] = pf[t, i]
                for u in range(max(born[i], t - (look - 1) * step), t, step):
                    z = pf[u, i]
                    if z == z: ref[i] = min(ref[i], z) if n < 0 else max(ref[i], z)
            m = r[t, i]; p = pf[t, i]; done = False
            if n != 0 and p == p and ref[i] > 0:
                x = xs if n < 0 else xl
                if x > 0:
                    d = max(x, kv * vol[t, i]); s = ref[i] * (1 + d) if n < 0 else ref[i] * (1 - min(d, .95)); last = p
                    for j in range(12):
                        z = (cl[j, t, i] if j == 0 else hi[j, t, i]) if n < 0 else (cl[j, t, i] if j == 0 else lo[j, t, i])
                        if z == z and ((n < 0 and z >= s) or (n > 0 and z <= s)): px = max(s, last) if n < 0 else min(s, last); m = px / p - 1; done = True; break
                        if cl[j, t, i] == cl[j, t, i]: last = cl[j, t, i]
            g += n * (m - (0. if done else pay[t, i])); e[i] = 1 + m
            if done: c += abs(n) * (1 + m) * extra; hits += 1; paid += n * (m - r[t, i]) - abs(n) * (1 + m) * extra; out[i] = t + rest; n = 0.
            cur[i] = n
        x = g - c; net[t - a] = x; y = max(1 + x, .05)
        for i in range(N): cur[i] *= e[i] / y
    return net, hits, paid
def go(G, W, P, X, J, step=4):
    a, b = (int(np.searchsorted(G["t"], pd.Timestamp(x))) for x in (A, B)); vol = np.nan_to_num(G["vol"], nan=.1); cb, cs = P["2 bps through"]; hours = pd.DatetimeIndex(G["t"][a:b])
    for xs, xl, kv, rest, extra, *look in J:
        net, h, paid = follow(W, G["r"], G["pay"], G["pf"], *X, cb, cs, xs, xl, vol, kv, rest, extra, .2, a, b, step, look[0] if look else 1); d = (1 + pd.Series(net, hours)).resample("D").prod() - 1; d = d[A:"2023-12-31"]; M = (1 + d).groupby(d.index.strftime("%Y-%m")).prod() - 1; y = " ".join(f"{(1 + d[str(q)]).prod() ** (30.4375 / len(d[str(q)])) - 1:+.1%}" for q in (2021, 2022, 2023)); print(f"shorts +{xs:.0%} longs -{xl:.0%} (at least {kv:g} daily moves), out {rest} h, pays {extra:.1%}, against the last {look[0] if look else 1} decisions: {Z1.f1(d)} worst day {d.min():.1%} | {y} | {h / len(d):.2f} stops a day, worth {paid / len(d) * 1e4:+.1f} bps a day", flush=True)
if __name__ == "__main__":
    import time; t = time.time()
    if sys.argv[1] == "hourly":      # z15.py hourly NAME: the positions of data/z16_<NAME>.npy, decided every hour
        import rounds.z16 as Z16, second_trade as ST
        G = ST.grid(B); X = path(G); W = np.nan_to_num(np.load(f"{E2.D}/z16_{sys.argv[2]}.npy").astype(float)); go(G, W, Z16.costs(G), X, [(0, 0, 0, 4, .01), (.3, 0, 0, 1, .01, 1), (.3, 0, 0, 4, .01, 1), (.3, 0, 0, 4, .01, 4), (.3, 0, 0, 4, .01, 12), (.3, 0, 0, 4, .01, 24), (.2, 0, 0, 4, .01, 1), (.2, 0, 0, 4, .01, 4), (.2, 0, 0, 4, .01, 24), (.25, 0, 0, 4, .01, 4), (.4, 0, 0, 4, .01, 4), (.3, 0, 0, 24, .01, 4), (.4, 0, 0, 4, .01, 24), (.5, 0, 0, 4, .01, 24), (.3, 0, 0, 4, .03, 4)], 1)
    else:
        G, bk, P = Z11.start(); X = path(G); print("paths", round(time.time() - t), "s", flush=True); M = Z14.matrices(G, "2021-01-01", low=.05); W = Z14.trade(G, bk, E2.onto(G, Z1.rows(), Z11.grab(sys.argv[1].split("+"))), Z1.universe(G, 400, 3e6), *M, .7, share=.35); W = np.nan_to_num(W)
        go(G, W, P, X, [(0, 0, 0, 4, .01), (.1, 0, 0, 4, .01), (.15, 0, 0, 4, .01), (.2, 0, 0, 4, .01), (.3, 0, 0, 4, .01), (.5, 0, 0, 4, .01), (.2, 0, 0, 24, .01), (.3, 0, 0, 24, .01), (.15, 0, 2, 4, .01), (.15, 0, 3, 4, .01), (0, .15, 0, 4, .01), (0, .2, 0, 4, .01), (0, .3, 0, 4, .01), (.3, .3, 0, 4, .01), (.2, .2, 0, 4, .01), (.2, .2, 0, 4, .02), (.3, .3, 0, 4, .03)])
    print(round(time.time() - t), "s")
