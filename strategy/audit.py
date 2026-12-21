"""Try to break the holdout result (no tuning here). usage: audit.py replay | placebo | luck"""
import sys
import numpy as np, pandas as pd
import engine as E
Z = np.load(f"{E.D}/frozen_holdout.npz", allow_pickle=True); H, net = Z["H"], Z["net"]; dates = pd.DatetimeIndex(Z["dates"]); a, b = (pd.Timestamp(x) for x in E.SPLITS["holdout"])
m = (dates >= a) & (dates < b); ms = lambda t: int(pd.Timestamp(t).value // 10**6)

def replay():
    """separate accounting straight from raw hourly + funding files, in units held rather than weights"""
    idx = np.where(m)[0]; T = len(idx); pnl = np.zeros(T); trade = np.zeros(T); prevend = None
    held = np.where(np.abs(H[idx]).sum(0) > 0)[0]; hour = 3600_000; day = 24 * hour; t_exec = np.array([ms(dates[i]) + day + hour for i in idx])
    endw = np.zeros((T, len(held))); W = H[idx][:, held]; bps = np.zeros((T, len(held)))
    for j, s in enumerate(Z["syms"][held]):
        k = pd.read_parquet(f"{E.D}/raw/{s}.parquet"); k = k[k.qv > 0]; tc = k.t.values + hour; c = k.c.values.astype(float)   # close time, close
        i0 = np.searchsorted(tc, t_exec, "right") - 1; i1 = np.searchsorted(tc, t_exec + day, "right") - 1
        on = W[:, j] != 0; assert (tc[i0[on]] == t_exec[on]).all(), s
        r = np.where(on, c[i1] / c[i0] - 1, 0.0)
        f = pd.read_parquet(f"{E.D}/fund/{s}.parquet"); ft = (f.t.values // 60000) * 60000; cs = np.r_[0, np.cumsum(f.rate.values.astype(float))]
        fr = cs[np.searchsorted(ft, t_exec + day, "right")] - cs[np.searchsorted(ft, t_exec, "right")]
        pnl += W[:, j] * (r - fr); endw[:, j] = W[:, j] * (1 + r)
        dq = k.groupby(k.t // day).qv.sum(); dq = dq.reindex(range(ms(a) // day - 40, ms(b) // day + 1)); adv = dq.rolling(30, min_periods=5).median()
        bps[:, j] = 5e-4 + np.clip(3e-4 * np.sqrt(1e8 / adv.reindex([(t - hour) // day - 1 for t in t_exec]).fillna(1e4).clip(lower=1e4).values), 1e-4, 50e-4)
    drift = np.r_[np.zeros((1, len(held))), endw[:-1] / (1 + pnl[:-1])[:, None]]; tr = np.abs(W - drift); tr[0] = 0; cost = (tr * bps).sum(1); x = pnl - cost
    print("replay  ", {k: round(float(v), 3) for k, v in E.stats(x).items()}); print("engine  ", {k: round(float(v), 3) for k, v in E.stats(net[m]).items()}, "max daily gap", np.abs(x - net[m])[1:].max().round(6))

def placebo():
    P = E.load(); r = {}
    for lag in (30, 60, 120, 240):
        X = np.zeros_like(H); X[lag:] = H[:-lag]; s = E.simulate(P, X, band=.2); r[f"stale {lag}d"] = round(E.stats(s["net"][m])["sharpe"], 2)
    X = np.zeros_like(H); rng = np.random.default_rng(0); sh = []
    for _ in range(6):                      # same weights each day, handed to random coins that were in play
        for t in np.where(m)[0]:
            c = np.where(P["tradable"][t] & P["crypto"] & (P["adv"][t] > 1e7) & (P["age"][t] > 30))[0]; w = H[t][H[t] != 0]
            X[t] = 0; pick = rng.permutation(c)[: len(w)]; X[t, pick] = w[: len(pick)]
        s = E.simulate(P, X); sh.append(E.stats((s["price"] + s["fund"])[m])["sharpe"])
    r["random coins, before costs"] = np.round(sh, 2).tolist(); print(r)
    s = E.simulate(P, H); C = H * (P["r"] - P["fund"]); c = pd.Series(C[m].sum(0), P["syms"]).sort_values(); print("best", c.tail(6).round(3).to_dict(), "worst", c.head(6).round(3).to_dict())
    print("sum of coin P&L", c.sum().round(2), "without best 5:", c.iloc[:-5].sum().round(2), "without best 10:", c.iloc[:-10].sum().round(2), "| long", np.where(H > 0, C, 0)[m].sum().round(2), "short", np.where(H < 0, C, 0)[m].sum().round(2))
    dead = H[m] * (~np.isfinite(np.r_[P["exec"][1:], P["exec"][-1:]]))[m]; print("days holding a coin into its delisting:", int((np.abs(dead).sum(1) > 0).sum()), "P&L there", (dead * P["r"][m]).sum().round(4))
    for cap in (1e5, 1e6, 5e6, 2e7):
        part = np.abs(H[m]) * cap / np.maximum(P["adv"][m], 1); print(f"${cap:,.0f}: largest position / daily volume: 99% {np.quantile(part[H[m] != 0], .99):.2%}, max {part.max():.2%}")

def luck():
    x = net[m]; rng = np.random.default_rng(0); n, L = len(x), 20; S, C, DD = [], [], []
    for _ in range(4000):
        i = (rng.integers(n, size=n // L + 1)[:, None] + np.arange(L)).ravel()[:n] % n; st = E.stats(x[i]); S.append(st["sharpe"]); C.append(st["cagr"]); DD.append(st["mdd"])
    q = lambda v: np.quantile(v, [.05, .5, .95]).round(2).tolist(); print("20-day block bootstrap 5/50/95%: sharpe", q(S), "cagr", q(C), "max dd", q(DD), "P(CAGR<0)", np.mean(np.array(C) < 0))
    y = dates.year
    for k in (2025, 2026): print(k, {a: round(float(b), 2) for a, b in E.stats(net[m & (y == k)]).items()}, "| BTC hold", {a: round(float(b), 2) for a, b in E.stats(Z["btc"][m & (y == k)]).items()})
    mt = pd.Series(x, dates[m]).add(1).resample("ME").prod().sub(1); print("months up", (mt > 0).mean().round(2), "best", mt.max().round(2), "worst", mt.min().round(2)); print("last 6 months", mt.tail(6).round(3).tolist())
if __name__ == "__main__": globals()[sys.argv[1]]()
