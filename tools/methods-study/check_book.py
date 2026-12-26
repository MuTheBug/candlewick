# The compiled book against the bot's own strategy code (echobot/bot/strategy.py).
#   python3 check_book.py <echo data dir>
import os, sys
import numpy as np, pandas as pd
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'echobot', 'bot'))
import strategy
from book import Book, stats
D = sys.argv[1]; B = Book(D); net, tn, W = B.run(B.trend, weights=True)
rd = lambda k: pd.read_pickle(f'{D}/{k}.pkl')[B.cols]
c, qv, F = rd('c'), rd('qv'), rd('funding')
V, _, _ = strategy.target_weights(c, qv); V = V.where(c.notna(), 0.0)
ref = strategy.book_returns(V, c.pct_change(fill_method=None), 7.0, F)
k = B.days('2020-04-03', '2026-11-30')
print('largest weight difference %.2e, largest daily return difference %.2e' % (np.abs(W - V.to_numpy())[k].max(), np.abs(net - ref.to_numpy())[k].max()))
for a, b in (('2020-04-03', '2023-12-31'), ('2024-01-01', '2026-11-30')):
    s = stats(net[B.days(a, b)]); print(a, b, 'Echo: %.0f%% a year, Sharpe %.2f, worst fall %.0f%%' % (s[0] * 100, s[1], s[2] * 100))
