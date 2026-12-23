# fifteenth search: where the profit of the fourteenth candidate (without its stop) came from, 2021-07..2024-12 only: by side, age, turnover, volatility of the coins, hour, and how long a forecast lasts. usage: UNI=all z32.py dry | UNI=all DATA=data/new z32.py test (only 2024 is read)
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, second_trade as ST, rounds.z20 as Z20
def load(last="2025-01-01"):
    G = ST.grid(Z20.END); z = np.load(f"{L.HOME}/z20_{Z20.TAG}_w.npz", allow_pickle=True); C = np.load(f"{L.HOME}/z20_{Z20.TAG}_costs.npz", allow_pickle=True); keep = np.isin(np.array(list(G["syms"])), z["syms"]); a = int(np.searchsorted(G["t"], pd.Timestamp(str(z["t0"])))); live = np.isfinite(G["c"]); born = np.where(live.any(0), live.argmax(0), 10 ** 9)[keep]; lo = a // 24 * 24; g = Z20.cut(G, lo, keep); born = born - lo; del G
    g["btc"], g["eth"] = [list(g["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]; o = a - lo; n = min(len(z["W"]), int((pd.Timestamp(last) - pd.Timestamp(str(z["t0"]))).total_seconds() // 3600)); W = np.zeros((o + n, keep.sum())); W[o:] = z["W"][:n]; m = o + n; full = lambda x: np.vstack([np.zeros((o, keep.sum())), x[:, keep][:n]]); K = {k: (v[:m] if np.ndim(v) >= 1 and len(v) == g["n"] and k not in ("syms", "at") else v) for k, v in g.items()}; K["n"] = m; return K, W, full(C["b1"]), full(C["s1"]), born, o
if __name__ == "__main__":
    t = time.time(); G, W, cb, cs, born, o = load(); net, c, Q = L.run(G, W, cb, cs, .2, 1); n, N = W.shape; pos = np.zeros((n, N)); q = np.zeros(N)
    for i in range(n): q = q + Q[i]; pos[i] = q; q = q * (1 + np.nan_to_num(G["r"][i]))
    gain = pos * np.nan_to_num(G["r"] - G["pay"]); fee = np.where(Q > 0, Q * cb, -Q * cs); days = (n - o) / 24; print("days", round(days), "profit a day %.2f%%, before costs %.2f%%" % ((gain.sum() - fee.sum()) / days * 100, gain.sum() / days * 100)); mk = np.abs(pos) > 1e-5; risk = np.abs(pos) * np.nan_to_num(G["vol"])
    def table(name, key, edges, labels):
        print(f"{name:22s} share of positions, of the risk; profit a day before and after costs in % of the account; per unit of risk after costs")
        for lab, (a, b) in zip(labels, zip(edges, edges[1:])): k = (key >= a) & (key < b); f = k & mk; tr = k & (np.abs(Q) > 0); g = gain[f].sum() - 0.; e = fee[tr].sum(); print(f"   {lab:18s} {np.abs(pos[f]).sum() / np.abs(pos).sum():5.0%} {risk[f].sum() / risk.sum():5.0%}  {g / days * 100:+.2f} {(g - e) / days * 100:+.2f}  {(g - e) / risk[f].sum() * 100:+.2f}")
    age = (np.arange(n)[:, None] - born[None, :]) / 24.; table("age, days", age, [0, 30, 60, 120, 240, 480, 1e9], ["to 30", "30-60", "60-120", "120-240", "240-480", "older"])
    table("side", np.sign(pos), [-1.5, 0, 1.5], ["short", "long"]); table("turnover a day", G["adv"], [0, 3e6, 5e6, 1e7, 2e7, 5e7, 2e8, 1e12], ["under 3M", "3-5M", "5-10M", "10-20M", "20-50M", "50-200M", "over 200M"])
    v = G["vol"] * 365 ** .5; table("volatility a year", np.nan_to_num(v), [0, .6, .8, 1., 1.3, 1.7, 2.5, 99], ["to 60%", "60-80%", "80-100%", "100-130%", "130-170%", "170-250%", "over 250%"])
    m = pd.Series(net, G["t"][:n])[o:]; h = m.groupby(m.index.hour).mean() * 24 * 100; print("by hour of the day, % a day:", " ".join(f"{i}:{x:+.1f}" for i, x in h.items())); w = m.groupby(m.index.dayofweek).mean() * 24 * 100; print("by day of the week (Mon..Sun):", " ".join(f"{x:+.2f}" for x in w))
    print(round(time.time() - t), "s")
