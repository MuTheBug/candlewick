# The ORB tables in docs/orb-study.md.
#
#   python3 -I analyse.py <out dir of orb.py>
#
# Chooses on 2020-02..2023-12 (stage A) by the monthly t of the trades' R on the 10 most traded
# coins, and reads 2024-01..2026-11 (stage B) once: the best variant overall, the best of each
# session and way, every family's median, and BTC and ETH on their own.
import json, math, os, sys
import numpy as np

D = sys.argv[1]
u = np.load(os.path.join(D, 'orb_top10.npy'))
alone = np.load(os.path.join(D, 'orb_coins.npy'))
meta = json.load(open(os.path.join(D, 'orb_meta.json')))
V = [tuple(v) for v in meta['variants']]
coins = meta['coins']
A, B = slice(1, 48), slice(48, 83)
SESSION = {'utc0': '00:00 UTC', 'london': 'London 08:00', 'ny': 'New York 09:30'}


def tstat(x):
    x = np.asarray(x, float)
    return float(x.mean() / x.std(ddof=1) * math.sqrt(len(x))) if len(x) > 2 and x.std() > 0 else 0.0


def stats(a, ms):
    n, r = a[ms, 0], a[ms, 1]
    N = n.sum()
    out = dict(n=N, R=r.sum() / N if N else 0.0, t=tstat(r), win=a[ms, 5].sum() / N if N and a.shape[-1] > 5 else float('nan'))
    if a.shape[-1] > 6:
        cn, cr = a[ms, 6], a[ms, 7]
        out['ctrl'] = cr.sum() / cn.sum() if cn.sum() else 0.0
        # Monthly R over the control's, the control scaled to the same number of trades.
        diff = r - np.where(cn > 0, cr * n / np.maximum(cn, 1), 0)
        out['tdiff'] = tstat(diff)
        out['longs'] = a[ms, 3].sum() / N if N else 0.0
        out['longR'] = a[ms, 4].sum() / max(a[ms, 3].sum(), 1)
        out['shortR'] = (r.sum() - a[ms, 4].sum()) / max(N - a[ms, 3].sum(), 1)
    return out


def name(v):
    s, R, hold, stop, tgt, way, flt = v
    return (f"{SESSION[s]}, {5 * R} min range, {way}, stop {'at the range' if stop == 'range' else '0.25 ATR'}, "
            f"{'target ' + format(tgt, 'g') + 'R' if tgt else 'no target'}, out after {hold // 12}h, filter {flt}")


def line(st):
    s = f"{st['n']:6.0f} trades, R/trade {st['R']:+.3f} (t {st['t']:+.2f}), wins {st['win']:.0%}"
    if 'ctrl' in st:
        s += f"; control {st['ctrl']:+.3f}, over it t {st['tdiff']:+.2f}; longs {st['longR']:+.3f}, shorts {st['shortR']:+.3f}"
    return s


rows = [(v, stats(u[i], A), stats(u[i], B)) for i, v in enumerate(V)]
ta = np.array([a['t'] for _, a, _ in rows])
tb = np.array([b['t'] for _, _, b in rows])
ra = np.array([a['R'] for _, a, _ in rows])
rb = np.array([b['R'] for _, _, b in rows])
print(f"{len(V)} variants on the 10 most traded coins (each month's top 10 by the 30 days before it)")
print(f"  stage A 2020-23: R/trade above 0 in {np.mean(ra > 0):.0%} of variants (median {np.median(ra):+.3f}), t above 2 in {np.mean(ta > 2):.0%}")
print(f"  stage B 2024-26: R/trade above 0 in {np.mean(rb > 0):.0%} of variants (median {np.median(rb):+.3f}), t above 2 in {np.mean(tb > 2):.1%}")
print(f"  rank correlation of A and B t: {np.corrcoef(np.argsort(np.argsort(ta)), np.argsort(np.argsort(tb)))[0, 1]:+.2f}")

order = np.argsort(-ta)
print("\nBest 10 on stage A, and what they did on stage B:")
for i in order[:10]:
    v, a, b = rows[i]
    print(f"  {name(v)}\n     A: {line(a)}\n     B: {line(b)}")

print("\nBest of each session and way on stage A, read on stage B:")
for s in SESSION:
    for way in ('follow', 'fade'):
        idx = [i for i in order if V[i][0] == s and V[i][5] == way]
        v, a, b = rows[idx[0]]
        print(f"  {name(v)}\n     A: {line(a)}\n     B: {line(b)}")

print("\nFamilies (median R/trade over their variants; share of variants above 0) A | B:")
for k, labels in ((0, SESSION), (1, {r: f'{5 * r} min range' for r in (1, 3, 6, 12)}), (5, {'follow': 'follow', 'fade': 'fade'}),
                  (3, {'range': 'stop at the range', 'atr': 'stop 0.25 ATR'}), (4, {1.0: '1R', 2.0: '2R', 3.0: '3R', 0.0: 'no target'}),
                  (2, {48: '4h', 96: '8h', 192: '16h'}), (6, {'none': 'no filter', 'trend': 'trend filter', 'narrow': 'narrow ranges'})):
    for key, lab in labels.items():
        sel = [i for i, v in enumerate(V) if v[k] == key]
        print(f"  {lab:18s} {np.median(ra[sel]):+.3f} ({np.mean(ra[sel] > 0):4.0%}) | {np.median(rb[sel]):+.3f} ({np.mean(rb[sel] > 0):4.0%})")

best = order[0]
print(f"\nChosen on stage A: {name(V[best])}")
a = u[best]
print("  by year: " + '  '.join(f"{2020 + y}: {a[12 * y:12 * y + 12, 1].sum() / max(a[12 * y:12 * y + 12, 0].sum(), 1):+.3f} "
                                   f"({a[12 * y:12 * y + 12, 0].sum():.0f})" for y in range(7)))

for sym in ('BTCUSDT', 'ETHUSDT'):
    if sym not in coins:
        continue
    c = alone[coins.index(sym)].astype(np.float64)
    pa = np.array([stats(c[i], A)['t'] for i in range(len(V))])
    pb = [stats(c[i], B) for i in range(len(V))]
    ra2 = np.array([stats(c[i], A)['R'] for i in range(len(V))])
    rb2 = np.array([p['R'] for p in pb])
    j = int(np.argmax(pa))
    print(f"\n{sym} alone: R/trade above 0 in {np.mean(ra2 > 0):.0%} of variants on A, {np.mean(rb2 > 0):.0%} on B "
          f"(medians {np.median(ra2):+.3f} | {np.median(rb2):+.3f})")
    print(f"  best on A: {name(V[j])}\n     A: {line(stats(c[j], A))}\n     B: {line(pb[j])}")
    for s in SESSION:
        idx = [i for i in np.argsort(-pa) if V[i][0] == s and V[i][5] == 'follow']
        i = idx[0]
        print(f"  best {SESSION[s]} follow on A: {name(V[i])}: A {stats(c[i], A)['R']:+.3f} (t {pa[i]:+.2f}) | "
              f"B {pb[i]['R']:+.3f} (t {pb[i]['t']:+.2f})")
