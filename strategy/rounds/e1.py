# nineteenth search (PROTOCOL19.md): what is new in the hourly gap between the perp and its index? 2021-07..2024-12 only.
# usage: UNI=all e1.py keep K (once for K = 1, 2: what the looks need -> data/e1_K.npz) | e1.py look
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd
D = "data"; HS = (1, 4, 12, 24); T0 = pd.Timestamp("2020-01-01")
def gaps(ts, syms):      # [hour, coin] of the four figures of the bar that closed at each hour of ts
    S = list(np.load("data/new/panel.npz", allow_pickle=True)["syms"]); at = np.full(len(S), -1); ix = {s: j for j, s in enumerate(syms)}
    for i, s in enumerate(S): at[i] = ix.get(s, -1)
    k0 = int((ts[0] - T0) // pd.Timedelta(hours=1)) - 1; O = np.full((4, len(ts), len(syms)), np.nan, np.float32)
    for q in range(4): z = np.load(f"{D}/prem1h/{q}.npz"); k, i = z["k"] - k0, at[z["i"]]; m = (k >= 0) & (k < len(ts)) & (i >= 0); O[:, k[m], i[m]] = z["v"][m].T
    return O
def keep(q):
    import rounds.z33 as Z, rounds.z51 as S, rounds.z1 as Z1
    X = Z.load(q); G = X["G"]; U = Z1.universe(G, 400, 1.5e6); mix = Z.forecast(X, S.B); o, h, l, c = gaps(G["t"], G["syms"]); np.savez(f"{D}/e1_{q}.npz", U=U, mix=mix.astype(np.float32), vol=G["vol"].astype(np.float32), beta=G["beta"].astype(np.float32), r=(G["r"] - G["pay"]).astype(np.float32), pf=G["pf"].astype(np.float32), close=G["c"].astype(np.float32), fund=G["fund"].astype(np.float32), adv=G["adv"].astype(np.float32), t=G["t"].values, syms=np.array(G["syms"]), btc=G["btc"], A=X["A"], B=X["B"], go=o, gh=h, gl=l, gc=c); print(q, U.shape, "gap known for", round(float(np.isfinite(c[U]).mean()), 4), "of the coins and hours", flush=True)
own = lambda x, U: x - np.nanmean(np.where(U, x, np.nan), 1)[:, None]
def total(r, k): c = np.vstack([np.zeros((1, r.shape[1])), np.cumsum(np.nan_to_num(r), 0, dtype=np.float64)]); o = np.full(r.shape, np.nan); o[k - 1:] = c[k:] - c[:-k]; return o
def mean(x, k): m = pd.DataFrame(x).rolling(k, min_periods=max(1, k // 2)).mean().values; return m
def ahead(z, h): c = np.vstack([np.zeros((1, z["r"].shape[1])), np.cumsum(np.nan_to_num(z["r"]), 0, dtype=np.float64)]); n = len(z["r"]); o = np.full(z["r"].shape, np.nan); o[:n - h] = c[h:n] - c[:n - h]; return o / (z["vol"] * (h / 24) ** .5)
def readings(z):      # in usual hourly moves of the coin, clipped; known at the full hour
    v = z["vol"] / 24 ** .5; g = {k: np.asarray(z[k], np.float64) for k in ("go", "gh", "gl", "gc")}; m = (g["go"] + g["gh"] + g["gl"] + g["gc"]) / 4; hod = (pd.DatetimeIndex(z["t"]).hour.values); n = len(m); F = {}
    m4 = mean(m, 4); m24 = mean(m, 24); m168 = mean(m, 168); lag = lambda x, k: np.vstack([np.full((k, x.shape[1]), np.nan), x[:-k]]); known = lag(m4, 0).copy(); r4 = (hod % 4); known = np.where((r4 == 0)[:, None], m4, np.nan); known = pd.DataFrame(known).ffill(limit=3).values      # what the app knows now: the last whole bar of 4 hours
    F["gap known now"] = known; F["gap now"] = g["gc"]; F["gap 1h"] = m; F["gap now - known"] = g["gc"] - known; F["gap 1h - known"] = m - known; F["gap now - 1h"] = g["gc"] - m; F["gap 1h - 24h"] = m - m24; F["gap 4h - 24h"] = m4 - m24; F["gap 24h - 168h"] = m24 - m168; F["gap change 1h"] = g["gc"] - lag(g["gc"], 1); F["gap change 4h"] = g["gc"] - lag(g["gc"], 4); F["gap high"] = g["gh"] - m; F["gap low"] = g["gl"] - m
    since = np.where(hod % 8 == 0, 8, hod % 8); c = np.vstack([np.zeros((1, m.shape[1])), np.cumsum(np.nan_to_num(m), 0)]); i = np.arange(n) + 1; F["gap since funding"] = (c[i] - c[np.maximum(i - since, 0)]) / since[:, None]; F["gap since funding - 24h"] = F["gap since funding"] - m24
    return {k: np.clip(x / v, -8, 8) for k, x in F.items()}
def fwl(y, x, b): return y - (np.nansum(y * b) / np.nansum(b * b)) * b
if __name__ == "__main__":
    t0 = time.time()
    if sys.argv[1] == "keep": keep(int(sys.argv[2]))
    if sys.argv[1] == "look":
        R = {}
        for q in (1, 2):
            z = dict(np.load(f"{D}/e1_{q}.npz", allow_pickle=True)); F = readings(z); w = z["U"] & np.isfinite(z["mix"]) & np.isfinite(z["gc"]) & (z["t"] >= np.datetime64(z["A"].item()))[:, None]; t, i = np.nonzero(w); b = own(z["mix"], w)[t, i].astype(np.float64); mo = pd.DatetimeIndex(z["t"]).strftime("%Y-%m").values[t]; code = pd.factorize(mo)[0]; print(q, w.shape, len(t), "rows", round(time.time() - t0), "s", flush=True)
            Y = {h: np.clip(own(ahead(z, h), w)[t, i], -4, 4) for h in HS}
            for n, x in F.items():
                x = np.nan_to_num(own(x, w)[t, i]); x = x / x.std(); xb = x - (x * b).sum() / (b * b).sum() * b; o = []
                for h in HS:
                    y = np.nan_to_num(Y[h]); e = y - (y * b).sum() / (b * b).sum() * b; m = np.bincount(code, xb * e) / np.sqrt(np.bincount(code, xb * xb) * np.bincount(code, e * e)); o.append((float((x * y).sum() / np.sqrt((x * x).sum() * (y * y).sum())), float(m.mean()), float(m.mean() / m.std() * len(m) ** .5)))
                R.setdefault(n, []).append(o)
            y0 = [float((b * np.nan_to_num(Y[h])).sum() / np.sqrt((b * b).sum() * (np.nan_to_num(Y[h]) ** 2).sum())) for h in HS]; print("the mix itself over", HS, "hours:", " ".join(f"{v:+.4f}" for v in y0), flush=True)
        print(f"{'worth alone / beyond the mix (t by months)':44s}", " | ".join(f"next {h} h: 21-23, 2024" for h in HS))
        for n, (a, b) in R.items(): print(f"{n:26s}", " | ".join(f"{a[j][0]:+.3f}/{a[j][1]:+.4f} ({a[j][2]:+.0f}) {b[j][0]:+.3f}/{b[j][1]:+.4f} ({b[j][2]:+.0f})" for j in range(len(HS))), flush=True)
    print(round(time.time() - t0), "s")
