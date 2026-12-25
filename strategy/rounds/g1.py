# twentieth search (PROTOCOL20.md), first look: how much of what the forecasts promise comes true for the longs and for the shorts, month by month, and whether a side's record says anything about its next weeks. Choosing years only (z33_1.pkl, z33_2.pkl).
# usage: UNI=all g1.py look 1 | look 2      (writes data/g1_K.npz: earned and promised by side, every 4 hours), then g1.py tell
import os, sys, time; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = sys.argv[:1]
import numpy as np, pandas as pd, rounds.z33 as Z, rounds.z1 as Z1, engine2 as E2
def promise(G, p, least=1.5e6, top=400):      # the forecasts as the optimiser gets them: expected return over a day, without Bitcoin's part
    U = Z1.universe(G, top, least); mu, ok, v = E2.neutral(G, np.where(U, p, np.nan) * G["vol"]); return np.where(ok, mu, 0.), ok, v
def ahead(G, h=24):      # what each coin made over the next h hours, funding paid, from the hour after the decision on
    x = np.nan_to_num(np.log1p(np.clip(np.nan_to_num(G["r"].astype(float)) - np.nan_to_num(G["pay"].astype(float)), -.95, None))); c = np.vstack([np.zeros((1, x.shape[1])), np.cumsum(x, 0)]); n = len(x); o = np.full(x.shape, np.nan); o[:n - h] = np.expm1(c[1 + h - 1:n][: n - h] - c[:n - h]); return o
def sides(G, p, every=4, lim=5.):      # earned and promised by each side: the forecasts' own bets (by their size for the coin's risk), over the next day, against the coins they were made neutral to
    mu, ok, v = promise(G, p); R = ahead(G); s = np.arange(3, G["n"] - 24, every); g = {k: G[k][s] for k in ("pf", "vol", "beta")}; Rn, _, _ = E2.neutral(g, np.where(ok[s], np.clip(R[s] / v[s], -lim, lim) * v[s], np.nan)); m, q = mu[s], 1 / v[s] ** 2; b = np.where(ok[s], m * q, 0.); k = 1 / np.maximum(np.sqrt((b * m).sum(1)), 1e-9)[:, None]; b = b * k * np.sqrt((b * m).sum(1))[:, None]; o = []
    for w in (m > 0, m < 0): o += [np.where(w, b * Rn, 0).sum(1), np.where(w, b * m, 0).sum(1)]
    return pd.DatetimeIndex(G["t"])[s], np.array(o).T
if __name__ == "__main__":
    t0 = time.time()
    if ARGS[0] == "look":
        k = int(ARGS[1]); X = Z.load(k); p = np.load(f"{Z.D}/a1_{k}.npz")["p"].astype(float); t, o = sides(X["G"], p); m = (t >= X["A"]) & (t < X["B"]); np.savez(f"{Z.D}/g1_{k}.npz", t=t[m].values, o=o[m]); print(k, o.shape, round(time.time() - t0), "s")
    if ARGS[0] == "tell":
        D = [np.load(f"{Z.D}/g1_{k}.npz") for k in (1, 2)]; F = pd.concat([pd.DataFrame(z["o"], pd.DatetimeIndex(z["t"]), columns=["Le", "Lp", "Se", "Sp"]) for z in D]); d = F.resample("D").sum(); d = d[(d.Lp > 0)]
        print("days", len(d), "| share of the promise in the longs", round(d.Lp.sum() / (d.Lp.sum() + d.Sp.sum()), 2))
        for s in "LS":
            e, q = d[s + "e"], d[s + "p"]; M = e.groupby(e.index.to_period("M")).sum() / q.groupby(q.index.to_period("M")).sum(); all_ = e.sum() / q.sum(); u = e - all_ * q; blk = u.groupby(np.arange(len(u)) // 5).sum(); per = len(u) / 5; se = blk.std() * np.sqrt(6.1) / (q.sum() / len(q) * 30.4); chi = ((M - all_) ** 2 / se ** 2).sum()
            print(f"{'longs ' if s == 'L' else 'shorts'}: earned / promised {all_:.2f}; one month's luck +-{se:.2f}, the months differ by +-{M.std():.2f}, chi2 {chi:.0f} for {len(M) - 1}"); print("   " + " ".join(f"{a.strftime('%y-%m')} {v:.2f}" for a, v in M.items()))
            for y, i in (("21-23", e.index < "2024"), ("2024", e.index >= "2024")): print(f"   {y}: {e[i].sum() / q[i].sum():.2f}", end="")
            print()
            for hl in (15, 30, 60, 120):
                a = e.shift(1).ewm(halflife=hl, min_periods=30).mean() / q.shift(1).ewm(halflife=hl, min_periods=30).mean(); out = []
                for h in (5, 10, 30):
                    f = (e.rolling(h).sum().shift(-h + 1) / q.rolling(h).sum().shift(-h + 1)); x = pd.concat([a, f], axis=1).dropna().iloc[::h].values; c = np.corrcoef(x.T)[0, 1]; b = np.polyfit(x[:, 0], x[:, 1], 1)[0]; out.append(f"next {h} days: corr {c:+.2f} (t {c * np.sqrt((len(x) - 2) / (1 - c * c)):+.1f}), slope {b:+.2f}")
                print(f"   record of half-life {hl} days ->", "; ".join(out))
    print(round(time.time() - t0), "s")
