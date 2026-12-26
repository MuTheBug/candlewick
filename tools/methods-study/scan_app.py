# Reads scan_app's lines: what the Auto Trader's own scan picked at the start of each month and what
# those picks made in it, the cloud rules against the trend rules.
#   python3 -I scan_app.py <out0.jsonl> <out1.jsonl> ...
import json, math, sys
import numpy as np

L = [json.loads(l) for f in sys.argv[1:] for l in open(f, encoding='utf-8')]
M0, M1 = min(x['m'] for x in L), max(x['m'] for x in L); t = lambda x: x.mean() / x.std(ddof=1) * math.sqrt(len(x)) if len(x) > 2 and x.std() > 0 else 0.0
cap = lambda r: max(-3, min(10, r)); R = {}
for who, take in (('the 3 it picks', lambda x: x['picked']), ('every pair that passes', lambda x: True)):
    print(f'== {who}')
    for rules in ('cloud', 'trend'):
        n, s, acc = (np.zeros(M1 + 1) for _ in range(3)); side = {True: [], False: []}
        for x in L:
            if x['rules'] == rules and 'symbol' in x and take(x):
                for _, r, long, *_ in x['trades']: n[x['m']] += 1; s[x['m']] += cap(r); acc[x['m']] += r * x['risk']; side[long].append((x['m'], cap(r)))
        R[who, rules] = s; f = lambda a, b: s[a:b].sum() / max(n[a:b].sum(), 1); y = lambda k: f(12 * k, min(12 * k + 12, M1 + 1))
        e = [np.mean([r for m, r in side[l] if m >= 48] or [0]) for l in (True, False)]
        print(f'{rules:6s} 2021 H2 {f(18, 24):+.3f} | 2022-23 {f(24, 48):+.3f} (t {t(s[24:48]):+.1f}, {n[24:48].sum():.0f} trades, {s[24:48].sum():+.0f}R) -> 2024-26 {f(48, M1 + 1):+.3f} (t {t(s[48:]):+.1f}, {n[48:].sum():.0f} trades, {s[48:].sum():+.0f}R; longs {e[0]:+.2f}, shorts {e[1]:+.2f}) | 2022..26 ' + ' '.join(f'{y(k):+.2f}' for k in range(2, 7))
              + f' | months up {np.mean(s[48:] > 0):.0%}, none traded {np.mean(n[48:] == 0):.0%} | account, sum of R x risk: 2022-23 {acc[24:48].sum():+.1f}%, 2024-26 {acc[48:].sum():+.1f}% (worst month {acc[48:].min():+.1f}%)')
    d = R[who, 'cloud'] - R[who, 'trend']; print(f'cloud minus trend, R a month: 2022-23 {d[24:48].mean():+.2f} (t {t(d[24:48]):+.1f}), 2024-26 {d[48:].mean():+.2f} (t {t(d[48:]):+.1f}), better in {np.mean(d[48:] > 0):.0%}, worse in {np.mean(d[48:] < 0):.0%} of months')
for rules in ('cloud', 'trend'):
    q = [x for x in L if x['rules'] == rules and 'passed' in x]; p = [x for x in L if x['rules'] == rules and 'symbol' in x]
    print(f"{rules}: {np.mean([x['scanned'] for x in q]):.0f} pairs scanned, {np.mean([x['passed'] for x in q]):.1f} passed, {np.mean([x['passed'] == 0 for x in q]):.0%} of scans passed none; on 4h {np.mean([x['tf'] == '4h' for x in p]):.0%}; " + ', '.join(f'{k} {sum(x["name"].startswith(k) for x in p) / len(p):.0%}' for k in (('Ichimoku', 'Gann') if rules == 'cloud' else ('EMA', 'Supertrend', 'Donchian', 'Turtle'))))
