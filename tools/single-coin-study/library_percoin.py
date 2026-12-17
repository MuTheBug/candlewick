# Each coin on its own, with the app's strategy library: for every coin, the best of the 123
# library strategies x 3 bar lengths (1h, 4h, daily) is chosen on 2020-01..2023-12 from that
# coin's trades alone, then read once on 2024-01..2026-11. Uses the arrays of
# tools/tuning-study/library_scan.cpp (the app's own backtest, fees and slippage, no funding).
#
#   python3 -I library_percoin.py <dir with lib24.npy, lib4.npy, lib1.npy and lib*.names.txt> <panel dir>
import math, os, sys
import numpy as np

D, P = sys.argv[1], sys.argv[2]
TFS = (24, 4, 1)
lib = np.stack([np.load(os.path.join(D, f'lib{tf}.npy')) for tf in TFS])  # tf, strategy, coin, month, field
names = [l.split('\t')[0] for l in open(os.path.join(D, 'lib24.names.txt'))]
syms = [l.strip() for l in open(os.path.join(P, 'symbols.txt'))]
A, B = slice(0, 48), slice(48, 83)
MIN_A = 20  # trades on 2020-23 for a candidate to count

n_a, r_a, q_a = (lib[:, :, :, A, k].sum(-1).astype(np.float64) for k in (0, 1, 2))
n_b, r_b = (lib[:, :, :, B, k].sum(-1).astype(np.float64) for k in (0, 1))
mean_a = r_a / np.maximum(n_a, 1)
sd_a = np.sqrt(np.maximum(q_a / np.maximum(n_a, 1) - mean_a ** 2, 1e-12))
t_a = np.where(n_a >= MIN_A, mean_a / sd_a * np.sqrt(n_a), -np.inf)  # tf, strategy, coin
mean_b = np.where(n_b > 0, r_b / np.maximum(n_b, 1), np.nan)


def label(tf, s):
    return f"{names[s]} on {'daily' if TFS[tf] == 24 else str(TFS[tf]) + 'h'}"


rows = []
for j in range(len(syms)):
    ok = (n_a[:, :, j] >= MIN_A) & (n_b[:, :, j] >= 5)
    if ok.sum() < 20:
        continue
    t = np.where(ok, t_a[:, :, j], -np.inf)
    tf, s = np.unravel_index(np.argmax(t), t.shape)
    cand_b = mean_b[:, :, j][ok]
    rows.append(dict(sym=syms[j], j=j, tf=tf, s=s, tA=t[tf, s], RA=mean_a[tf, s, j], nA=n_a[tf, s, j],
                     RB=mean_b[tf, s, j], nB=n_b[tf, s, j], sumB=r_b[tf, s, j],
                     candB=np.nanmean(cand_b), pct=np.mean(cand_b < mean_b[tf, s, j]), cands=int(ok.sum())))

RB = np.array([r['RB'] for r in rows]); CB = np.array([r['candB'] for r in rows]); TA = np.array([r['tA'] for r in rows])
PCT = np.array([r['pct'] for r in rows]); NB = np.array([r['nB'] for r in rows]); SB = np.array([r['sumB'] for r in rows])
print(f"{len(rows)} coins with 20+ candidates (strategy x bar length with {MIN_A}+ trades on 2020-23 and 5+ on 2024-26)")
print(f"  each coin's own best on 2020-23: t {np.median(TA):.2f} median, {np.mean(TA > 3):.0%} above t 3")
print(f"  ...read on 2024-26: R/trade above 0 on {np.mean(RB > 0):.0%} of coins, median {np.median(RB):+.3f}, "
      f"all chosen trades together {SB.sum() / NB.sum():+.3f} ({NB.sum():.0f} trades)")
print(f"  a random strategy of the same coin, 2024-26: median {np.median(CB):+.3f}; the chosen one beat the coin's "
      f"median candidate on {np.mean(PCT > 0.5):.0%} of coins (average percentile {np.mean(PCT):.0%})")
for lo in (3, 4, 5):
    m = TA > lo
    if m.sum():
        print(f"  coins whose best had t > {lo} on 2020-23 ({m.sum()}): 2024-26 R/trade above 0 on {np.mean(RB[m] > 0):.0%}, "
              f"median {np.median(RB[m]):+.3f}, together {SB[m].sum() / NB[m].sum():+.3f}")

# The same choice made once for all coins: the strategy x bar length with the best t over every coin's trades.
na, ra, qa = n_a.sum(2), r_a.sum(2), q_a.sum(2)
ma = ra / np.maximum(na, 1); ta = ma / np.sqrt(np.maximum(qa / np.maximum(na, 1) - ma ** 2, 1e-12)) * np.sqrt(na)
tf, s = np.unravel_index(np.argmax(ta), ta.shape)
pooled = np.array([mean_b[tf, s, r['j']] for r in rows])
pn = np.array([n_b[tf, s, r['j']] for r in rows]); pr = np.array([r_b[tf, s, r['j']] for r in rows])
print(f"\nOne choice for every coin: {label(tf, s)} (2020-23 R/trade {ma[tf, s]:+.3f}, t {ta[tf, s]:.1f})")
print(f"  2024-26 on the same coins: R/trade above 0 on {np.mean(pooled[~np.isnan(pooled)] > 0):.0%}, "
      f"median {np.nanmedian(pooled):+.3f}, together {pr.sum() / max(pn.sum(), 1):+.3f} ({pn.sum():.0f} trades)")
both = ~np.isnan(pooled)
print(f"  per-coin choice beat the one choice on {np.mean(RB[both] > pooled[both]):.0%} of coins")

print("\nThe most traded coins:")
for sym in ('BTCUSDT', 'ETHUSDT', 'SOLUSDT', 'BNBUSDT', 'XRPUSDT', 'DOGEUSDT', 'ADAUSDT', 'LINKUSDT', 'AVAXUSDT', 'LTCUSDT'):
    r = next((r for r in rows if r['sym'] == sym), None)
    if r:
        print(f"  {sym:9s} best on 2020-23: {label(r['tf'], r['s'])}\n"
              f"            2020-23 {r['RA']:+.3f}R x {r['nA']:.0f} (t {r['tA']:.1f}) -> 2024-26 {r['RB']:+.3f}R x {r['nB']:.0f}; "
              f"the coin's median candidate {r['candB']:+.3f}, chosen beat {r['pct']:.0%} of {r['cands']}")
