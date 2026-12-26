# The tables of docs/single-coin-study.md, from the output of sweep.py.
#
#   python3 -I analyse.py <out dir of sweep.py> <1h panel dir>
import math, os, sys
import numpy as np
from scipy.stats import spearmanr

D, P = sys.argv[1], sys.argv[2]
names = open(os.path.join(D, 'variants.txt')).read().split('\n')[:-1]
coins = open(os.path.join(D, 'coins.txt')).read().split()
NDAYS, A_END = 2526, 1461
Z = {s: np.load(os.path.join(D, s + '.npz')) for s in coins}
HOLD = names.index('daily | buy and hold | long only')
SH, CAGR, MDD, ENT, DAYS = range(5)
panel_syms = [x.strip() for x in open(os.path.join(P, 'symbols.txt'))]
close = np.load(os.path.join(P, 'c.npy'), mmap_mode='r')


def perf(x):
    """Sharpe, CAGR and max drawdown of daily log returns."""
    x = np.asarray(x, float)
    if len(x) < 30 or x.std() == 0:
        return float('nan'), float('nan'), float('nan')
    cum = np.cumsum(x)
    dd = np.max(np.maximum.accumulate(np.maximum(cum, 0)) - cum)
    return x.mean() / x.std() * math.sqrt(365), math.expm1(x.sum() * 365 / len(x)), -math.expm1(-dd)


def spot(sym, a, b):
    """CAGR of the coin's price alone (no funding, no costs) over days a..b-1."""
    c = np.asarray(close[:, panel_syms.index(sym)], float)
    return math.expm1(math.log(c[b * 24 - 1] / c[a * 24 - 1]) * 365 / (b - a))


def pct(x):
    return f"{x * 100:+.0f}%"


def fmt(p):
    return f"Sharpe {p[0]:+.2f}, {pct(p[1])} a year, worst drawdown {-p[2] * 100:.0f}%"


rows = []
for s in coins:
    z = Z[s]; A, B = z['A'], z['B']; ib = int(z['bestA_index'])
    if ib < 0:
        continue
    d0, d1 = int(z['d0']), int(z['d1'])
    ok = (A[:, ENT] >= 10 * A[:, DAYS] / 1461) | (np.arange(len(names)) == HOLD)
    rho = spearmanr(A[ok, SH], B[ok, SH]).statistic
    rows.append(dict(s=s, ib=ib, A=A[ib], B=B[ib], hA=A[HOLD], hB=B[HOLD], medB=np.nanmedian(B[ok, SH]),
                     medBc=np.nanmedian(B[ok, CAGR]), pctB=np.mean(B[ok, SH] < B[ib, SH]), rho=rho,
                     dsr=float(z['dsr']), d0=d0, d1=d1, ok=ok, spotB=spot(s, A_END, d1)))
print(f"{len(rows)} coins, {len(names)} variants each "
      f"({sum(1 for r in rows if r['d1'] < NDAYS)} delisted during 2024-26, kept to their last day)\n")

bA = np.array([r['A'][SH] for r in rows]); bB = np.array([r['B'][SH] for r in rows])
cB = np.array([r['B'][CAGR] for r in rows]); hB = np.array([r['hB'][SH] for r in rows]); hc = np.array([r['hB'][CAGR] for r in rows])
print("1. Each coin's best variant on 2020-23 (by Sharpe), read once on 2024-26")
print(f"  on 2020-23 the best looked strong: median Sharpe {np.median(bA):+.2f}, "
      f"median {pct(np.median([r['A'][CAGR] for r in rows]))} a year")
print(f"  ...but the deflated Sharpe (which allows for {len(names)} tries) passes 0.95 on "
      f"{np.mean([r['dsr'] > 0.95 for r in rows]):.0%} of coins (median {np.median([r['dsr'] for r in rows]):.2f})")
print(f"  2024-26: made money on {np.mean(cB > 0):.0%} of coins; median Sharpe {np.median(bB):+.2f}, median {pct(np.median(cB))} a year")
print(f"  holding the coin (perpetual, with funding): median Sharpe {np.median(hB):+.2f}, median {pct(np.median(hc))} a year; "
      f"spot price alone median {pct(np.median([r['spotB'] for r in rows]))} a year")
print(f"  the pick beat holding on {np.mean(bB > hB):.0%} of coins (Sharpe); beat the coin's median variant on "
      f"{np.mean([r['pctB'] > 0.5 for r in rows]):.0%} (median variant Sharpe {np.median([r['medB'] for r in rows]):+.2f})")
print(f"  rank correlation of a variant's Sharpe on 2020-23 and 2024-26, within a coin: median {np.median([r['rho'] for r in rows]):+.2f}")
print(f"  the picks were buy-and-hold on {sum(r['ib'] == HOLD for r in rows)} coins")

# Equal-weight book of the picks: each living coin gets the same share, rebalanced daily.
def book(series_of, days):
    out = []
    for d in days:
        xs = [math.expm1(series_of(r)[d]) for r in rows if r['d0'] <= d < r['d1']]
        out.append(math.log1p(np.mean(xs)) if xs else 0.0)
    return np.array(out)

days_B = range(A_END, NDAYS)
pick_book = book(lambda r: Z[r['s']]['bestA'], days_B)
hold_book = book(lambda r: Z[r['s']]['hold'], days_B)
print(f"  all {len(rows)} picks together, equal weight: {fmt(perf(pick_book))}")
print(f"  holding all {len(rows)} coins, equal weight: {fmt(perf(hold_book))}")

fam = {}
for r in rows:
    tf, f, d = names[r['ib']].split(' | ')
    key = f"{tf} {f.split()[0]} {d}"
    fam.setdefault(key, []).append(r['B'][SH])
print("  what the picks were (bar length, family, side): " +
      ', '.join(f"{k} {len(v)}" for k, v in sorted(fam.items(), key=lambda kv: -len(kv[1]))[:8]))

print("\n2. One choice for every coin: the variant with the best median Sharpe on 2020-23")
okall = np.array([r['ok'] for r in rows]).mean(0) >= 0.8
medA = np.nanmedian(np.array([Z[r['s']]['A'][:, SH] for r in rows]), 0)
medA[~okall] = -np.inf
g = int(np.argmax(medA))
gB = np.array([Z[r['s']]['B'][g] for r in rows])
print(f"  {names[g]}: 2020-23 median Sharpe {medA[g]:+.2f}")
print(f"  2024-26: made money on {np.mean(gB[:, CAGR] > 0):.0%} of coins, median Sharpe {np.median(gB[:, SH]):+.2f}, "
      f"median {pct(np.median(gB[:, CAGR]))} a year; beat holding on {np.mean(gB[:, SH] > hB):.0%}")
print(f"  per-coin picks beat this one choice on {np.mean(bB > gB[:, SH]):.0%} of coins")

print("\n3. Walk-forward: every January, each coin takes its best variant of the years before")
for mode, label in (('roll', 'the 2 years before'), ('all', 'all the years before')):
    for a, lab in ((731, '2022-26'), (A_END, '2024-26')):
        ps, hs, wins = [], [], 0
        for r in rows:
            lo = max(a, r['d0'] + 365)
            if lo >= r['d1']:
                continue
            p = perf(Z[r['s']]['wf_' + mode][lo:r['d1']]); h = perf(Z[r['s']]['hold'][lo:r['d1']])
            ps.append(p); hs.append(h); wins += p[0] > h[0]
        ps, hs = np.array(ps), np.array(hs)
        bk = book(lambda r: Z[r['s']]['wf_' + mode], range(a, NDAYS))
        print(f"  {label}, {lab}: made money on {np.mean(ps[:, 1] > 0):.0%} of {len(ps)} coins, median Sharpe {np.nanmedian(ps[:, 0]):+.2f} "
              f"(holding {np.nanmedian(hs[:, 0]):+.2f}), median {pct(np.nanmedian(ps[:, 1]))} a year (holding {pct(np.nanmedian(hs[:, 1]))}); "
              f"beat holding on {wins / len(ps):.0%}; all coins together {fmt(perf(bk))}")
print(f"  holding all coins together, 2022-26: {fmt(perf(book(lambda r: Z[r['s']]['hold'], range(731, NDAYS))))}")

print("\n4. The big coins")
for s in ('BTCUSDT', 'ETHUSDT', 'SOLUSDT', 'BNBUSDT', 'XRPUSDT', 'DOGEUSDT', 'ADAUSDT', 'LINKUSDT', 'AVAXUSDT', 'LTCUSDT', 'TRXUSDT', 'DOTUSDT'):
    r = next((r for r in rows if r['s'] == s), None)
    if r is None:
        continue
    z = Z[s]
    wf = perf(z['wf_roll'][A_END:r['d1']])
    print(f"  {s}: best on 2020-23 = {names[r['ib']]}")
    print(f"    2020-23 {fmt(r['A'])} (holding: {fmt(r['hA'])}); deflated Sharpe {r['dsr']:.2f}")
    print(f"    2024-26 {fmt(r['B'])}, {r['B'][ENT]:.0f} entries")
    print(f"    holding 2024-26: {fmt(r['hB'])}; spot price alone {pct(r['spotB'])} a year")
    print(f"    the pick beat {r['pctB']:.0%} of the coin's variants on 2024-26; walk-forward (2 years) 2024-26: {fmt(wf)}; "
          f"its picks {[names[k].replace(' | ', ' ') if k >= 0 else '-' for k in z['wf_pick_roll'][2:]]}")
    # The best 5 on 2020-23 and their 2024-26
    A, B = z['A'], z['B']; sh = np.where(r['ok'], A[:, SH], -np.inf); top = np.argsort(-sh)[:5]
    print("    best 5 on 2020-23 -> 2024-26 Sharpe: " + ', '.join(f"{A[k, SH]:+.2f} -> {B[k, SH]:+.2f}" for k in top))

print("\n5. Hindsight: the best 2024-26 results of any variant on any coin, and where they stood on 2020-23")
allB = [(Z[r['s']]['B'][k, SH], Z[r['s']]['B'][k, CAGR], r['s'], k, r) for r in rows for k in np.where(r['ok'])[0]]
allB.sort(key=lambda x: -x[0])
for shB, cg, s, k, r in allB[:10]:
    A = Z[s]['A']; rank = int((np.where(r['ok'], A[:, SH], -np.inf) > A[k, SH]).sum()) + 1
    print(f"  {s} {names[k]}: 2024-26 Sharpe {shB:+.2f}, {pct(cg)} a year; on 2020-23 Sharpe {A[k, SH]:+.2f}, "
          f"rank {rank} of {int(r['ok'].sum())}")
n_good = sum(1 for x in allB if x[0] > 1.5)
print(f"  variants with a 2024-26 Sharpe above 1.5: {n_good} of {len(allB)} ({n_good / len(allB):.1%})")

print("\n6. Families on every coin, unchosen: median over coins of (variant Sharpe - holding Sharpe), 2020-23 | 2024-26")
groups = {}
for k, n in enumerate(names):
    tf, f, d = n.split(' | ')
    groups.setdefault(f"{tf:5s} {f.split()[0]:11s} {d}", []).append(k)
res = []
for g_, ks in groups.items():
    ea = np.nanmedian([np.nanmedian(Z[r['s']]['A'][ks, SH]) - r['hA'][SH] for r in rows])
    eb = np.nanmedian([np.nanmedian(Z[r['s']]['B'][ks, SH]) - r['hB'][SH] for r in rows])
    ab = np.nanmedian([np.nanmedian(Z[r['s']]['B'][ks, SH]) for r in rows])
    res.append((eb, ea, ab, g_))
res.sort(reverse=True)
for eb, ea, ab, g_ in res[:12]:
    print(f"  {g_:48s} {ea:+.2f} | {eb:+.2f}   (2024-26 Sharpe {ab:+.2f})")
print("  ...")
for eb, ea, ab, g_ in res[-5:]:
    print(f"  {g_:48s} {ea:+.2f} | {eb:+.2f}   (2024-26 Sharpe {ab:+.2f})")

print("\n7. Choosing the coin: does a stronger pick on 2020-23 mean a better 2024-26?")
order = sorted(rows, key=lambda r: -r['A'][SH])
print(f"  rank correlation across coins of the pick's 2020-23 Sharpe and its 2024-26 Sharpe: "
      f"{spearmanr([r['A'][SH] for r in rows], [r['B'][SH] for r in rows]).statistic:+.2f}; "
      f"of its deflated Sharpe and 2024-26 Sharpe: {spearmanr([r['dsr'] for r in rows], [r['B'][SH] for r in rows]).statistic:+.2f}")
for r in order[:10]:
    print(f"  {r['s']:10s} 2020-23 Sharpe {r['A'][SH]:+.2f} ({names[r['ib']]}) -> 2024-26 {fmt(r['B'])}; holding {pct(r['hB'][CAGR])} a year")
print(f"  these 10: median {pct(np.median([r['B'][CAGR] for r in order[:10]]))} a year on 2024-26; "
      f"the other {len(order) - 10}: {pct(np.median([r['B'][CAGR] for r in order[10:]]))}")

print("\n8. BTC on its own, every variant")
r = next(r for r in rows if r['s'] == 'BTCUSDT'); z = Z['BTCUSDT']; A, B = z['A'], z['B']; ok = r['ok']
print(f"  {ok.sum()} variants: {np.mean(B[ok, CAGR] > 0):.0%} made money on 2024-26, {np.mean(B[ok, CAGR] > B[HOLD, CAGR]):.0%} beat holding "
      f"the perpetual ({pct(B[HOLD, CAGR])} a year), {np.mean(B[ok, CAGR] > r['spotB']):.0%} beat the spot price ({pct(r['spotB'])} a year)")
o = [k for k in np.argsort(-np.where(ok, A[:, SH], -np.inf)) if ok[k]]
for lo, hi, lab in ((0, 10, 'best 10'), (0, 50, 'best 50'), (len(o) - 50, len(o), 'worst 50')):
    sel = o[lo:hi]
    print(f"  the {lab} on 2020-23: 2024-26 median Sharpe {np.median(B[sel, SH]):+.2f}, median {pct(np.median(B[sel, CAGR]))} a year")
for k in np.argsort(-np.where(ok, B[:, SH], -np.inf))[:5]:
    print(f"  best on 2024-26 in hindsight: {names[k]}: {fmt(B[k])}; on 2020-23 Sharpe {A[k, SH]:+.2f}")
