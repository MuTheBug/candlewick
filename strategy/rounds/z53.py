# fifteenth search: does the order book say something the forecasts do not know? usage: UNI=all z53.py look   (2024, the months in data/book)
import glob, sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z51 as S, rounds.z52 as B
def books(X, files=None):      # the snapshots as [hour, coin, 2, 10] on the panel of a stretch: row t closes at G["t"][t]
    G = X["G"]; at = {s: i for i, s in enumerate(G["syms"])}; O = np.full((*G["pf"].shape, 2, 10), np.nan, np.float32); t0 = G["t"][0]
    for f in sorted(files or glob.glob(f"{B.HOME}/*.npz")):
        z = np.load(f); d = ((pd.DatetimeIndex(z["day"]) - t0).total_seconds() // 3600).astype(int).values + 1; c = np.array([at.get(s, -1) for s in z["sym"]])
        for h in range(24): r = d + h; k = (c >= 0) & (r >= 0) & (r < G["n"]); O[r[k], c[k]] = z["v"][k, h]
    return O
def mean(x, n): m = np.isfinite(x); c = lambda a: np.vstack([np.zeros((1, x.shape[1])), np.cumsum(a, 0, dtype=np.float64)]); a, b = c(np.where(m, x, 0.)), c(m); o = np.full(x.shape, np.nan); k = np.maximum(b[n:] - b[:-n], 1); o[n - 1:] = np.where(b[n:] - b[:-n] >= n / 2, (a[n:] - a[:-n]) / k, np.nan); return o
def readings(O, G):      # [(name, matrix)]
    L = {}; adv = np.maximum(G["adv"], 1e5) / 1440
    for w, q in ((0, "hour"), (1, "last 5 min")):
        v = O[:, :, w].astype(np.float64); v = np.where(v > 0, v, np.nan); bid = {k: v[:, :, 5 - k] for k in (1, 2, 5)}; ask = {k: v[:, :, 4 + k] for k in (1, 2, 5)}
        for k in (1, 2, 5): L[f"lean {k}% {q}"] = np.log(bid[k] / ask[k])
        L[f"lean 1% against 5% {q}"] = L[f"lean 1% {q}"] - L[f"lean 5% {q}"]; L[f"lean 2% to 5% {q}"] = np.log((bid[5] - bid[2]).clip(1) / (ask[5] - ask[2]).clip(1)); L[f"money {q}"] = np.log((bid[2] + ask[2]) / adv)
    for k in (1, 2, 5): x = L[f"lean {k}% hour"]; m = mean(x, 24); L[f"lean {k}% day"] = m; L[f"lean {k}% week"] = mean(x, 168); L[f"lean {k}% now less day"] = L[f"lean {k}% last 5 min"] - m; L[f"lean {k}% day less week"] = m - mean(x, 168)
    m = L["money hour"]; L["money now less day"] = L["money last 5 min"] - mean(m, 24); L["money day less week"] = mean(m, 24) - mean(m, 168)
    return L
if __name__ == "__main__":
    t0 = time.time(); X = Z.load(2); G = X["G"]; O = books(X); U = S.Z1.universe(G, 400, 1.5e6); L = readings(O, G); p = S.own(Z.forecast(X, S.B), U); print("read", round(time.time() - t0), "s"); have = np.isfinite(L["lean 1% hour"]) & U & np.isfinite(p); print("rows", have.sum(), "coins at a time", round(have.sum() / have.any(1).sum(), 1))
    Y_ = {h: S.own(np.clip(S.ahead(X, h), -4, 4), have) for h in (1, 2, 4, 12, 24)}
    for n, x in {"the mix": p, **L}.items():
        x = S.own(np.clip(x, *np.nanquantile(x[have], (.005, .995))), have); o = []
        for h, y in Y_.items():
            k = have & np.isfinite(x) & np.isfinite(y); a, b, q = x[k], y[k], S.own(p, have)[k]; t = np.nonzero(k)[0]; e = a - q * (a @ q) / (q @ q); d = pd.Series(e * b).groupby(t // 24).sum(); o.append(f"{S.worth(a, b):+.4f} ({S.worth(e, b):+.4f}, t {d.sum() / np.sqrt((d ** 2).sum()):+.1f})")
        print(f"{n:28s} " + "  ".join(o), flush=True)
    print(round(time.time() - t0), "s")
