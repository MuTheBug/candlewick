# The four strategies chosen on 2020-2023, judged on 2024-2026:
#   python3 -I chosen.py analyse.py results_1h.tsv results_4h.tsv results_1d.tsv
import sys, collections, math
exec(open(sys.argv[1]).read().split("CH = range")[0])  # load() and stats() from analyse.py
CH = range(0, 48); TE = range(48, 84)
chosen = ['fib4 real bounce ema200 atr1.5 2.5R', 'fib4 real break ema200 atr1.5 2.5R',
          'mtf3 real bounce ema200 atr1.5 2.5R', 'mtf3 real break ema200 swing3 2.5R']
for tfname, f in (('1h', sys.argv[2]), ('4h', sys.argv[3]), ('1D', sys.argv[4])):
    d = load(f)
    print(f"=== {tfname}")
    for lab in chosen:
        pl = lab.replace(' real ', ' PLACEBO ')
        c, t, pc, pt = stats(d[lab], CH), stats(d[lab], TE), stats(d[pl], CH), stats(d[pl], TE)
        yrs = [stats(d[lab], range(48 + 12 * k, min(84, 60 + 12 * k)))['mean'] for k in range(3)]
        lo, sh = stats(d[lab], TE, (0,)), stats(d[lab], TE, (1,))
        print(f"  {lab:38s} 2020-23: n={c['n']:6.0f} {c['mean']:+.3f}R t={c['t']:+.1f} (moved levels {pc['mean']:+.3f}) | 2024-26: n={t['n']:6.0f} {t['mean']:+.3f}R t={t['t']:+.1f} win {t['win']:.0%} (moved levels {pt['mean']:+.3f}, t={pt['t']:+.1f}) by year {yrs[0]:+.3f} {yrs[1]:+.3f} {yrs[2]:+.3f} long {lo['mean']:+.3f} (n={lo['n']:.0f}) short {sh['mean']:+.3f} (n={sh['n']:.0f})")
