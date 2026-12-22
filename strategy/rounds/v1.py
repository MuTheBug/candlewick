# tenth search, step 1: what follows an extreme hour, by half-year, and does one half-year's map tell the next one's? Only to 2023-12
import sys, numpy as np, pandas as pd, tails as TL
np.seterr(all="ignore"); G = TL.base(TL.load("2024-01-01")); U, r, v, m = G["U"], G["r"], G["vol"], G["m"][:, None]; vp = np.vstack([v[:1], v[:-1]]); X = {}
for n in (1, 4, 24, 72): X[f"move {n}h"] = TL.roll(r, n) / (np.vstack([v[:1]] * n + [v[:-n]]) * n ** .5); X[f"own move {n}h"] = TL.roll(r - m, n) / (np.vstack([v[:1]] * n + [v[:-n]]) * n ** .5)
X["low of the hour"] = (np.log(G["l"]) - np.vstack([G["lc"][:1], G["lc"][:-1]])) / vp; X["high of the hour"] = (np.log(G["h"]) - np.vstack([G["lc"][:1], G["lc"][:-1]])) / vp; lq = np.log(G["qv"] + 1); X["turnover 1h"] = lq - np.log(TL.roll(G["qv"], 168, "mean") + 1); X["turnover 24h"] = np.log(TL.roll(G["qv"], 24, "mean") + 1) - np.log(TL.roll(G["qv"], 720, "mean") + 1)
f24 = TL.roll(G["fund"], 24); X["funding 24h"] = f24; X["funding 24h against 7 days"] = f24 - TL.roll(G["fund"], 168) / 7; lo, hi = TL.roll(G["l"], 168, "min"), TL.roll(G["h"], 168, "max"); X["place in the week's range"] = (G["c"] - lo) / (hi - lo); X["volatility 24h against 30 days"] = np.log(TL.roll(r ** 2, 24, "mean") / v ** 2) / 2
ti, ci = np.nonzero(U); hy = pd.DatetimeIndex(G["t"])[ti]; hy = hy.year.values * 2 + (hy.month.values > 6); hs = [h for h in range(2020 * 2 + 1, 2024 * 2)]; cost = 2 * G["cost"][ti, ci]; print(len(ti), "coin-hours to", G["t"][-1]); R = {}
for H in (1, 4, 12, 24, 72):
    y = TL.ahead(G, H); mk = np.nanmean(np.where(U, y, np.nan), 1); y = (y - mk[:, None])[ti, ci]; y = np.clip(y, -.5, 1.)
    for k, x in X.items():
        x = x[ti, ci]
        for side, p in ((-1, .001), (-1, .01), (-1, .05), (1, .05), (1, .01), (1, .001)):
            q = np.nanquantile(x, p if side < 0 else 1 - p); s = (x <= q) if side < 0 else (x >= q); e = []
            for h in hs:
                j = s & (hy == h) & np.isfinite(y); e.append((y[j].mean() * 1e4, j.sum(), y[j].std() / max(j.sum(), 1) ** .5 * 1e4 * max(1, (j.sum() / max(len(np.unique(ti[j] // H)), 1)) ** .5)) if j.sum() >= 30 else (np.nan, j.sum(), np.nan))
            R[k, f"{'lowest' if side < 0 else 'highest'} {p:.1%}", H] = [a for a, _, _ in e] + [np.nansum([b for _, b, _ in e]), cost[s].mean() * 1e4] + [a / c for a, _, c in e]
C = [f"{h // 2}H{h % 2 + 1}" for h in hs]; R = pd.DataFrame(R, C + ["events", "round trip"] + ["t " + c for c in C]).T; R.to_pickle(f"{TL.D}/v1_map.pkl"); M = R[C]
print("\nmean own return after the event in bps, by half-year; the 45 largest by |mean| / spread, among those above the round trip"); s = M.mean(axis=1); o = (s.abs() / M.std(axis=1)).where(s.abs() > R["round trip"]).sort_values(ascending=False).dropna().index[:45]
for i in o: print(f"  {i[0]:28s} {i[1]:13s} {i[2]:3d}h " + " ".join(f"{a:+6.0f}" for a in M.loc[i]) + f" | mean {s[i]:+5.0f}, round trip {R.loc[i, 'round trip']:.0f}, {int(R.loc[i, 'events'])} events")
print("\ndoes one half-year's map tell the next one's? rank correlation of all cells, and of the cells with |t| > 2 in the first; what those made next, in the same direction, before and after the round trip")
for a, b in zip(C[:-1], C[1:]): q = M[[a, b]].dropna(); t = R.loc[q.index, "t " + a].abs() > 2; w = q[t]; g = np.sign(w[a]) * w[b]; print(f"  {a} -> {b}: {q.corr('spearman').iloc[0, 1]:+.2f} | {int(t.sum())} cells {w.corr('spearman').iloc[0, 1]:+.2f}, next {g.mean():+.0f} bps, after costs {(g - R.loc[w.index, 'round trip']).mean():+.0f}; the 20 best by t: {(np.sign(q[a]) * q[b])[R.loc[q.index, 't ' + a].abs().sort_values(ascending=False).index[:20]].mean():+.0f}")
