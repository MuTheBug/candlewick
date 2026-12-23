# fourteenth search: the candidate with small accounts (Bybit's smallest order is 5 USDT), the app's rule for what is too small, price 2 bps through the orders, without the stop. The account stays at its size (profits taken out) or keeps its profits ("grow").
# usage: UNI=all z24.py dry [MONEY ...]      UNI=all DATA=data/new z24.py test [MONEY ...]   (after the one test)      z24.py dry|test grow MONEY
import os, sys, time; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, limits as L, second_trade as ST, rounds.z1 as Z1, rounds.z20 as Z20
if __name__ == "__main__":
    t = time.time(); G = ST.grid(Z20.END); z = np.load(f"{L.HOME}/z20_{Z20.TAG}_w.npz", allow_pickle=True); C = np.load(f"{L.HOME}/z20_{Z20.TAG}_costs.npz", allow_pickle=True); keep = np.isin(np.array(list(G["syms"])), z["syms"]); a = int(np.searchsorted(G["t"], pd.Timestamp(str(z["t0"])))); lo = a // 24 * 24; g = Z20.cut(G, lo, keep); assert list(g["syms"]) == list(z["syms"]); del G
    g["btc"], g["eth"] = [list(g["syms"]).index(s) for s in ("BTCUSDT", "ETHUSDT")]; o = a - lo; n = len(z["W"]); full = lambda x: np.vstack([np.zeros((o, keep.sum())), x, np.zeros((g["n"] - n - o, keep.sum()))]); W = full(z["W"]); cb, cs = (full(C[f"{s}1"][:, keep][:n]) for s in "bs"); A, B = Z20.A, str((g["t"][o + n - 1] + pd.Timedelta(hours=1)).date()); M = [x for x in sys.argv[2:] if x != "grow"] or ["200", "1000", "5000"]
    P = [("all", A, B)] if Z20.DRY else [("2024", "2024-01-01", "2025-01-01"), ("2025-26", "2025-01-01", B)]
    for m in map(float, M):
        if "grow" in sys.argv: e = L.grow(g, W, cb, cs, m, A, B, **L.RULE["mended"]); print(f"${m:,.0f} with its profits, every 4 h: ", {str(k.date()): round(v) for k, v in e.resample("QS").last().items()}); continue
        d, held, turn, num = L.small(g, W, cb, cs, m, A, B, step=1, **L.RULE["mended"]); print(f"${m:>7,.0f}: " + " | ".join(f"{k} {Z1.f1(d[x:y])}" for k, x, y in P) + f" | {held:.0f} coins, {turn:.1f} times the account a day, {num:.1f} orders an hour", flush=True)
    print(round(time.time() - t), "s")
