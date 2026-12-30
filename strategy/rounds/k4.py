# twenty-third search (PROTOCOL23.md, item 3): what comes after a notice of an exchange, from the next full hour on, beyond the market and beyond what the app forecasts, funding included. Choosing years only.
# usage: UNI=all k4.py look
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z1 as Z1, engine2 as E2
HS = (24, 72, 168); ORDER = ("delisting at Binance", "warning at Binance", "delisting at Upbit or Bithumb", "warning at Upbit or Bithumb", "delisting at Bybit", "listing in won", "spot listing at Binance", "futures listing at Binance", "futures listing at Bybit", "listing at Coinbase", "listing elsewhere")
def notices(): return pd.read_csv(f"{Z.D}/notices.csv", names=["group", "ticker", "ms", "exchange"])
def coin(syms):      # ticker -> column; Binance trades cheap coins by the thousand or million
    at = {}
    for i, s in enumerate(syms):
        b = s[:-4] if s.endswith("USDT") else None
        if b is None: continue
        for k in ("1000000", "1000", "1M"):
            if b.startswith(k) and len(b) > len(k): at.setdefault(b[len(k):], i)
        at[b] = i
    return at
def events(X, late=1.):      # the notices on coins the app may trade at the next full hour that is at least so many minutes away: group, row, column, minutes from the notice to that hour
    G = X["G"]; at = coin(G["syms"]); T = pd.DatetimeIndex(G["t"]).values.astype("datetime64[ms]").astype(np.int64); a, b = (int(np.searchsorted(T, pd.Timestamp(X[q]).value // 10 ** 6)) for q in "AB"); N = notices(); N = N[(N.ms >= T[a]) & (N.ms < T[min(b, len(T) - 1)])]; i = np.array([at.get(t, -1) for t in N.ticker]); t = np.searchsorted(T, N.ms.values + int(late * 60000)); ok = (i >= 0) & (t < len(T)); N = N[ok].assign(t=t[ok], i=i[ok]); N["wait"] = (T[N.t.values] - N.ms.values) / 60000; return N
def after(X):      # what each coin brings from each hour on, beyond Bitcoin's part and the mean of all coins; prices, funding apart
    G = X["G"]; b = np.where(np.isfinite(G["beta"]), G["beta"], 1.); U = Z1.universe(G, 400, 1.5e6); n = np.maximum(U.sum(1), 1)[:, None]; f = lambda x: x - (np.where(U, x, 0.).sum(1)[:, None] / n); x = f(np.nan_to_num(G["r"]) - b * np.nan_to_num(G["r"])[:, [G["btc"]]]); pay = np.nan_to_num(G["pay"]); C = [np.cumsum(np.vstack([np.zeros(z.shape[1]), z]), 0) for z in (x, pay)]; T = len(x); go = lambda c, h: c[np.minimum(np.arange(T) + h, T)] - c[:-1]; return U, {h: (go(C[0], h) - go(C[1], h), go(C[1], h)) for h in HS}
if __name__ == "__main__":
    t0 = time.time(); R = {}
    for k in (1, 2):
        X = Z.load(k); G = X["G"]; p = np.load(f"{Z.D}/a1_{k}.npz"); U, Y = after(X); m, ok, v = E2.neutral(G, np.where(U, p["p"].astype(float), np.nan) * G["vol"]); s = np.arange(int(np.searchsorted(G["t"], pd.Timestamp(X["A"]))), len(U) - 168, 6); B = {}
        for h in HS: q = ok[s]; a, y = m[s][q], Y[h][0][s][q]; w = 1 / v[s][q] ** 2; B[h] = (a * y * w).sum() / (a * a * w).sum()
        N = events(X); t, i = N.t.values, N.i.values; live = U[t, i] & ok[t, i]; have = np.isfinite(G["pf"][t, i]); print(f"stretch {k}: {len(N)} notices on coins with a contract, {live.sum()} of them on coins the app may trade then; what a unit of forecast brings in 24, 72, 168 hours", [round(float(B[h]), 2) for h in HS], flush=True); N = N[live]; t, i = N.t.values, N.i.values
        for h in HS: N[f"y{h}"], N[f"f{h}"], N[f"e{h}"] = Y[h][0][t, i], Y[h][1][t, i], Y[h][0][t, i] - B[h] * m[t, i]
        N["held"] = p["W"][np.minimum(t, len(U) - 1), i]; N["fc"] = m[t, i]; N["vol"] = v[t, i]; N["stretch"] = k; R[k] = N
    N = pd.concat(R.values()); N.to_pickle("/dev/shm/k1/k4.pkl"); print("\nper group and stretch: coins, hours with a notice; mean % over 24, 72, 168 hours (t over hours with a notice): what the coin brings, funding included | beyond the app's forecast | funding alone (+ paid by who is long); share that fell in 24 h; the app held, % of the account (Normal)")
    for g in ORDER:
        for k in (1, 2, 0):
            d = N[(N.group == g) & ((N.stretch == k) | (k == 0))]
            if not len(d): print(f"{g:30s} {('21-23', '2024', 'both')[k - 1]:5s} none"); continue
            c = d.groupby(["stretch", "t"])[[f"{a}{h}" for a in "yef" for h in HS]].mean(); z = lambda q: f"{c[q].mean() * 100:+6.1f} ({c[q].mean() / (c[q].std() / len(c) ** .5) if len(c) > 2 else np.nan:+.1f})"
            print(f"{g:30s} {('21-23', '2024', 'both')[k - 1]:5s} {len(d):4d} {len(c):4d}  " + " ".join(z(f"y{h}") for h in HS) + " | " + " ".join(z(f"e{h}") for h in HS) + " | " + " ".join(f"{c[f'f{h}'].mean() * 100:+.2f}" for h in HS) + f" | {(d.y24 < 0).mean():.0%} | {d.held.mean() * 100:+.1f}")
    print(round(time.time() - t0), "s")
