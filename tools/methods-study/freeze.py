# Fixes every choice from 2020-23 before 2024-26 is read: writes frozen.json. final.py reads it.
#   python3 freeze.py <dir of alone*.npy> <pairs dir>
import json, sys
import numpy as np

sys.argv, args = [sys.argv[0], sys.argv[1], 'x'], sys.argv      # analyse_alone runs only when called with one argument
from analyse_alone import CH, FILT, UNIV, load, table
from pairs import sharpe

out = {'rule': 'A trade rule or filter goes in the app if, on 2024-26, it still makes money after costs (R > 0, monthly t >= 1) and beats the app\'s own '
               'trend rules on the same bars (4h, 20 biggest coins). An addition to Echo goes in if, at the same volatility target, both the Sharpe ratio and '
               'the yearly growth over 2024-26 as a whole are higher than Echo\'s, and the Sharpe ratio is higher in at least two of the three years.'}
alone = []; MINN = {24: 100, 4: 200, 1: 400}
for tf in (24, 4, 1):
    a, v = load(tf); T = table(a, CH); M = np.array([x[0] for x in v])
    for m in dict.fromkeys(M):
        best = None
        for (f, u), r in T.items():
            k = np.where((M == m) & (r['n'] >= MINN[tf]), r['t'], -99); q = int(np.argmax(k))
            if best is None or k[q] > best[0]: best = (float(k[q]), q, f, u, float(r['R'][q]), int(r['n'][q]), float(r['td'][q]))
        t, q, f, u, R, n, td = best; alone.append(dict(tf=tf, variant=q, name=v[q], filter=f, coins=u, R=round(R, 3), n=n, t=round(t, 2), t_control=round(td, 2)))
out['alone'] = alone
out['filters_4h_trend_rules'] = ['ichi_cloud|large', 'amt_value|small', 'ichi_score|large', 'flow_trend|small', 'amt_poc|medium', 'momentum80']
out['systems'] = 'systems.json, each on its own and all 18 with equal money'
out['model'] = {'4h': 'trees on all twelve methods, best 10% of signals, refitted each January', '1h': 'the same, best 5%', 'control': 'the same without the twelve methods; the 3 best triggers of the years before'}
pr = []
for f in ('pairs4_20', 'pairs24_20'):
    z = np.load(f'{args[2]}/{f}.npz'); s = sharpe(z['pnl'][:, 93:1461].astype(np.float64)); g = z['pi'] != z['pj']; s = np.where(g, s, -9)
    pr += [dict(set=f, pair=[str(z['names'][z['pi'][q]]), str(z['names'][z['pj'][q]])], sharpe=round(float(s[q]), 2)) for q in np.argsort(-s)[:10]]
out['pairs'] = pr
out['echo_plus_50'] = [['ichi_cloud|24h|medium'], ['ichi_score|24h|medium'], ['pnf_signal|4h|medium'], ['renko_dir|24h|medium'], ['ichi_cloud|24h|medium', 'ichi_score|24h|medium', 'pnf_signal|4h|medium', 'renko_dir|24h|medium'], ['ALL TWELVE']]
out['order_flow_book'] = {'main': 'market buys minus sells as a share of volume, EMA of 10, 20 and 30 days, ranks averaged; long the top 20%, short the bottom 20%; smoothing 3/5/8 days', 'also': ['20 days only', '15 a side', '10 a side', '8 a side', '10 a side with data one day late']}
out['echo_plus_flow'] = {'main': 'Echo and the main order-flow book at equal risk in one account, 80% volatility target, gross at most 3', 'also': ['flow at half of Echo\'s risk', 'Echo with +50% ichi_cloud|24h|medium, plus flow', 'plus all 18 systems as a third equal part']}
json.dump(out, open('frozen.json', 'w'), indent=1)
for x in alone: print(f'{x["tf"]:2d}h {" / ".join(x["name"]):62s} {x["filter"]:15s} {x["coins"]:9s} n={x["n"]:6d} R={x["R"]:+.3f} t={x["t"]:+.1f} (against control {x["t_control"]:+.1f})')
