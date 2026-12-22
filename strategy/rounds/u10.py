# ninth search, second approach: when should the book's own trades be placed? For every trade, how far the price had gone the trade's way h hours after the decision (00:00 UTC), in bps per dollar traded. DATA=data/old0 for the old years
import numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl
def trades(W, band=.2):      # signed trades of each day as the engine makes them, and positions held after them
    P = O.D.P; s = E.simulate(P, W, band=band); H, r = s["W"], P["r"]; cur = np.vstack([np.zeros((1, H.shape[1])), H[:-1] * (1 + r[:-1]) / np.maximum(1 + s["net"][:-1], .05)[:, None]]); return H - cur, H, s
def hourly_close(): P = O.D.P; f = {s: i for i, s in enumerate(np.load(f"{E.D}/panel.npz", allow_pickle=True)["syms"])}; return pd.DataFrame(np.asarray(np.load(f"{E.D}/h_c.npy", mmap_mode="r")[:len(P["dates"]) * 24][:, [f[s] for s in P["syms"]]])).ffill(limit=6).values
if __name__ == "__main__":
    Sl.start("all"); P = O.D.P; D, H, s = trades(O.fin(O.D.W0)); c = hourly_close(); T, N = D.shape; hs = (-24, -12, -6, -3, -2, -1, 0, 1, 2, 3, 4, 6, 8, 10, 12, 16, 20, 23); base = np.full((T, N), np.nan); base[:T - 1] = c[23:-1:24][:T - 1]; Y = {}
    for h in hs: q = np.full((T, N), np.nan); i = np.arange(T) * 24 + 23 + h; g = (i >= 0) & (i < len(c)); q[g] = c[i[g]]; Y[h] = q / base - 1
    d = pd.DatetimeIndex(P["dates"]); per = [("2017-12..2020-06", "2017-12-01", "2020-07-01")] if O.OLD else [("2020-07..2023-12", "2020-07-01", "2024-01-01"), ("2024", "2024-01-01", "2025-01-01"), ("2025-01..2026-11", "2025-01-01", "2026-12-01")]
    for t, a, b in per:
        m = (d >= a) & (d < b); print(f"== {t}: traded {np.abs(D[m]).sum(1).mean():.2f} of the account a day, {(np.abs(D[m]) > 1e-6).sum(1).mean():.0f} orders; cost now {1e4 * s['cost'][m].sum() / np.abs(D[m]).sum():.1f} bps per dollar")
        for nm, k in (("all trades", np.ones((T, N), bool)), ("opening or adding", np.sign(D) == np.sign(H)), ("closing or cutting", np.sign(D) != np.sign(H)), ("buys", D > 0), ("sells", D < 0)):
            v = np.where(k, D, 0); vol = np.abs(v[m]).sum(); x = {h: np.nansum(v * Y[h], 1)[m] for h in hs}; print(f"  {nm:20s} ({vol / np.abs(D[m]).sum():.0%}) " + " ".join(f"{h:+d}h {1e4 * x[h].sum() / vol:+.1f}" for h in hs))
            if nm == "all trades": z = x[1]; se = 1e4 * z.std() * len(z) ** .5 / vol; print(f"  {'':20s} first hour {1e4 * z.sum() / vol:+.1f} bps, uncertainty +-{se:.1f}; a month: {z.mean() * 30:+.2%} of the account")
