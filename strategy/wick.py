"""Wick catcher. At each hourly close every liquid coin gets resting limit orders k hourly volatilities away; they live one hour and are then priced again.
A fill counts only if the hour traded `thru` beyond the order. Out at market `hold` hours after the last fill. Sizes are fixed so that everything filling at once stays within `gmax`."""
import numpy as np, pandas as pd, numba as nb, hours as Hh, trades as Tr
MAKER = 2e-4
@nb.njit(cache=True)
def sim(c, h, l, v, U, fee, slip, fund, ks, sz, side, hold, stop, thru, maker, xslip, late):
    T, N = c.shape; K = len(ks); w = np.zeros(N); age = np.zeros(N, nb.int64); used = np.zeros((N, K), nb.bool_); net = np.zeros(T); gross = np.zeros(T); avg = np.zeros(N); fills = 0; trades = 0; wins = 0; pc = np.zeros(N); perc = np.zeros((T, 2)); last = np.zeros(N)
    for t in range(1, T):
        p = 0.; k = 0.; G = 0.; nf = 0
        for i in range(N):
            x = c[t, i]; y = c[t - 1, i]; g = 0.
            if w[i] != 0.:
                if np.isfinite(x): r = x / last[i] - 1.; g += w[i] * r; w[i] *= 1. + r; last[i] = x; age[i] += 1
                else: g -= abs(w[i]) * .05; w[i] = 0.; used[i, :] = False      # stopped trading: 5% worse than the last price
            if np.isfinite(x) and np.isfinite(y) and U[t - 1, i]:
                for j in range(K):
                    if used[i, j]: continue
                    lim = y * np.exp(-side * ks[j] * v[t - 1, i]); hit = l[t, i] < lim * (1 - thru) if side > 0 else h[t, i] > lim * (1 + thru)
                    if hit:
                        if late: lim = max(lim, x) if side > 0 else min(lim, x); z = sz[j]      # no credit for the bounce inside the hour: the worse of the order price and the close
                        else: z = sz[j]
                        g += side * z * (x / lim - 1.); w[i] += side * z * x / lim; k += z * maker; g -= z * maker; used[i, j] = True; age[i] = 0; last[i] = x; fills += 1; nf += 1
            if w[i] != 0.:
                f = fund[t, i]
                if np.isfinite(f): g -= w[i] * f
            pc[i] += g; p += g
            if w[i] != 0. and (age[i] >= hold or (stop > 0 and pc[i] < -stop * sz.sum())):
                q = abs(w[i]) * (fee + slip[t, i] * xslip); p -= q; pc[i] -= q; trades += 1; wins += pc[i] > 0; w[i] = 0.; pc[i] = 0.; used[i, :] = False
            G += abs(w[i])
        net[t] = p; gross[t] = G; perc[t, 0] = nf; e = max(1. + p, .05)
        for i in range(N): w[i] /= e
    return net, gross, fills, trades, wins, perc
def init(end="2024-01-01", **k):
    global G; G = Hh.load(end, **k); G["zero"] = np.zeros_like(G["U"]); return G
def run(ks=(6., 8., 12.), sz=None, side=1, hold=12, stop=0., thru=1e-3, maker=MAKER, xslip=2., late=False, top=60, gmax=3., v=None, U=None, mult=1.):
    ks = np.array(ks, float); u = (G["U"] & (G["rk"] < top)) if U is None else U; s = np.full(len(ks), gmax / top / len(ks)) if sz is None else np.array(sz, float) * gmax / top / np.sum(sz)
    return sim(G["c"], G["h"], G["l"], G["vol"] if v is None else v, u, G["fund"], ks, s, side, hold, stop, thru, maker, xslip, late, Hh.FEE * mult) if False else sim(G["c"], G["h"], G["l"], G["vol"] if v is None else v, u, Hh.FEE * mult, G["slip"] * np.float32(mult), G["fund"], ks, s, side, hold, stop, thru, maker * mult, xslip, late)
def line(tag, r, sp=None, fall=.25):
    import ride as R; sp = sp or R.SP; x = Tr.daily(r[0]); d = pd.date_range("2020-01-01", periods=len(x)); q = [Tr.rep(x, d, *s) for s in sp]; a = q[-1]; f, z = R.at_fall(x, d, *sp[-1], fall=fall); m20 = x[(d >= "2020-03-05") & (d < "2020-03-20")]
    print(f"{tag:44s} SR " + " ".join(f"{s['sharpe']:+.2f}" for s in q) + f" | {a['month']:+.1%}/mo won {a['won']:.0%} worst mo {a['worst']:+.0%} DD {a['dd']:.0%} worst day {x[(d >= sp[-1][0]) & (d < sp[-1][1])].min():+.0%} | at a 25% fall x{f:.1f} {z['month']:+.1%}/mo | trades {r[3]} won {r[4] / max(r[3], 1):.0%} max gross {r[1].max():.1f} | Mar 2020 {np.prod(1 + m20) - 1:+.0%} (worst day {m20.min():+.0%})", flush=True)
