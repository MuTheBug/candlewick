# sixteenth search: is a forecast worth the same in every kind of coin and at every time? Slope of what came on what was forecast, by groups, on both choosing stretches; and the optimiser with forecasts corrected by such slopes, learned on the months before.
# usage: UNI=all a4.py slopes | ...
import sys, time
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z41 as T, rounds.a1 as A, rounds.a3 as A3, engine2 as E2
def ahead(G, h):      # each coin's move over the next h hours from the fill on, less its share of Bitcoin's, funding paid
    r = np.nan_to_num(G["r"]) - np.nan_to_num(G["pay"]); x = r - np.where(np.isfinite(G["beta"]), G["beta"], 1.) * r[:, [G["btc"]]]; c = np.cumsum(np.vstack([np.zeros(x.shape[1]), x]), 0); n = len(x); e = np.minimum(np.arange(n) + h, n); return c[e] - c[:n]
def groups(X, mu, ok):
    G = X["G"]; vol = np.where(ok, G["vol"], np.nan); rank = lambda x: pd.DataFrame(np.where(ok, x, np.nan)).rank(axis=1, pct=True).values; t = pd.DatetimeIndex(G["t"]); p = mu / G["vol"]; rp = rank(np.abs(p)); f = pd.DataFrame(G["fund"]).rolling(24, min_periods=1).sum().values; r24 = pd.DataFrame(np.nan_to_num(G["r"])).rolling(24).sum().shift(1).values / vol; r1 = np.vstack([np.zeros((1, mu.shape[1])), np.nan_to_num(G["r"][:-1])]) / vol * 24 ** .5; n = np.cumsum(np.isfinite(G["pf"]), 0); m = np.abs(np.nan_to_num(G["r"])).mean(1); calm = pd.Series(m).ewm(halflife=24).mean().shift(1); calm = (calm / calm.rolling(24 * 60, min_periods=240).median()).values
    q = lambda x, b: [(f"{lo:g}-{hi:g}", (x > lo) & (x <= hi)) for lo, hi in zip(b, b[1:])]; col = lambda k: np.repeat(k[:, None], mu.shape[1], 1)
    return {"side": [("long", mu > 0), ("short", mu < 0)], "size of the forecast (place)": q(rp, [0, .5, .8, .95, 1]), "volatility (place)": q(rank(vol), [0, .2, .4, .6, .8, 1]), "turnover (place)": q(rank(G["adv"]), [0, .2, .4, .6, .8, 1]), "months listed": q(n / 730, [0, 3, 6, 12, 100]), "hour (UTC)": [(f"{a}-{a + 4}", col((t.hour >= a) & (t.hour < a + 4))) for a in range(0, 24, 4)], "day": [("week", col(t.dayofweek < 5)), ("weekend", col(t.dayofweek >= 5))], "market against its usual moves": q(col(calm), [0, .75, 1, 1.4, 99]), "last day's move, in usual ones": q(r24, [-99, -1.5, -.5, .5, 1.5, 99]), "last hour's move, in usual ones": q(r1, [-99, -1.5, -.5, .5, 1.5, 99]), "funding of the last day": q(f, [-9, -.002, 0, .0003, .001, 9])}
def rows(X, p, h=24):
    G = X["G"]; k = A3.ready(X, p); mu, ok = k["mu"], k["ok"] & (k["mu"] != 0); a, b = (int(np.searchsorted(G["t"], pd.Timestamp(X[z]))) for z in "AB"); on = np.zeros(mu.shape, bool); on[a:min(b, G["n"]) - h] = True; return mu, ok & on, ahead(G, h)
if __name__ == "__main__":
    t = time.time(); P = {k: np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float) for k in (1, 2)}; X = {k: Z.load(k) for k in (1, 2)}
    if sys.argv[1] == "slopes":
        R = {}
        for k in (1, 2):
            G = X[k]["G"]
            for h in (4, 24):
                mu, on, y = rows(X[k], P[k], h); w = np.where(on, 1 / G["vol"] ** 2, 0.); s = lambda m: (w * mu * y * m).sum() / (w * mu * mu * m).sum(); al = s(on); R[k, h, "all", ""] = al
                for g, L in groups(X[k], mu, on).items():
                    for n, m in L: R[k, h, g, n] = s(m & on) / al
        for g in dict.fromkeys(q[2] for q in R): print(f"{g:32s}", " | ".join(f"{n}: " + ", ".join("/".join(f"{R[k, h, g, n]:.2f}" for h in (4, 24)) for k in (1, 2)) for n in dict.fromkeys(q[3] for q in R if q[2] == g)), flush=True)
    print(round(time.time() - t), "s")
