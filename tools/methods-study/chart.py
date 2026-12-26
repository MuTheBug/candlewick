# The picture of the study: a 200 USDT account from January 2022, Echo alone against Echo with the
# order-flow book (volumes known a day late), as account200.py replays it.
#   python3 chart.py <echo data dir> <panel dir> <out.png>
import sys
import numpy as np
import pandas as pd
import matplotlib
matplotlib.use('Agg')
import matplotlib.dates as mdates
import matplotlib.pyplot as plt
import live
from account200 import account
from book import EXCLUDE, Book, _simulate, _target
from flow import daily
from flow2 import echo

EXCLUDE.update(('BTC', 'ETH')); B = Book(sys.argv[1]); V, TB, _ = daily(sys.argv[2], B); on = V > 0; r = np.where(on, (2 * TB - V) / np.where(on, V, 1), 0.0)
W = echo(B); a = int(np.searchsorted(B.index, pd.Timestamp('2022-01-01', tz='UTC'))); n = len(B.R) - a
go = lambda T: pd.Series(account(T, B.R, B.F, B.has, a, n, 1.0, 7e-4, 200.0, 0.10, 5.0)[0], B.index[a:])
S = [('Echo + order flow', '#257de0', go(live.weights(B, r, on, 1))),
     ('Echo alone', '#f47230', go(np.where(B.has, _target(W, _simulate(W, B.R, np.zeros_like(B.F), 7e-4)[0], .8, 30, 6.0, 3.0), 0.0)))]
TXT, TXT2, GRID, LINE = '#191919', '#666666', '#e6e6e6', '#bdbdbd'
fig, (ax, dx) = plt.subplots(2, 1, figsize=(10, 7), dpi=200, sharex=True, gridspec_kw=dict(height_ratios=(3, 1.25), hspace=0.16))
fig.patch.set_facecolor('#ffffff')
for x in (ax, dx):
    x.set_facecolor('#ffffff'); x.grid(True, which='major', color=GRID, lw=0.8); x.set_axisbelow(True)
    for sp in ('top', 'right', 'left'): x.spines[sp].set_visible(False)
    x.spines['bottom'].set_color(LINE); x.tick_params(which='both', colors=TXT2, labelsize=9, length=0)
    x.axvline(pd.Timestamp('2024-01-01', tz='UTC'), color=TXT2, lw=1.5, ls=(0, (6, 4)), zorder=1)
for lab, col, s in S:
    ax.plot(s.index, s, color=col, lw=2, solid_capstyle='round', label=lab)
    dx.plot(s.index, s / s.cummax() - 1, color=col, lw=1.6, solid_capstyle='round')
    ax.plot([s.index[-1]], [s.iloc[-1]], marker='o', ms=8, color=col, mec='#ffffff', mew=2, zorder=5)
    ax.annotate(f'{lab}\n{s.iloc[-1]:,.0f}', (s.index[-1], s.iloc[-1]), xytext=(9, 0), textcoords='offset points', va='center', color=TXT, fontsize=9)
    f = s / s.cummax() - 1; k = f.idxmin()
    dx.plot([k], [f[k]], marker='o', ms=7, color=col, mec='#ffffff', mew=2, zorder=5)
    dx.annotate(f'{f[k]:.0%}'.replace('-', '−'), (k, f[k]), xytext=(7, -3), textcoords='offset points', va='top', color=TXT, fontsize=9)
ax.set_yscale('log'); ax.set_yticks([200, 500, 1000, 2000, 5000, 10000, 20000, 40000]); ax.minorticks_off(); ax.set_ylim(130, 60000)
ax.yaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: f'{v:,.0f}'))
dx.set_ylim(-0.68, 0.03); dx.set_yticks([0, -.2, -.4, -.6]); dx.yaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: f'{v:.0%}'.replace('-', '−')))
ax.text(pd.Timestamp('2024-01-12', tz='UTC'), 48000, '2024 on: months that played no part\nin choosing the order-flow book', color=TXT2, fontsize=9, va='top',
        bbox=dict(fc='#ffffff', ec='none', pad=2))
dx.xaxis.set_major_locator(mdates.YearLocator()); dx.xaxis.set_major_formatter(mdates.DateFormatter('%Y'))
ax.set_xlim(B.index[a], B.index[-1] + pd.Timedelta(days=235))
ax.legend(loc='upper left', frameon=False, fontsize=9, labelcolor=TXT, handlelength=1.6)
ax.set_title('200 USDT in the Echo trader from January 2022, all of it kept trading (USDT, log scale)', color=TXT, fontsize=11, loc='left', pad=12)
dx.set_title('Fall from the highest money so far', color=TXT, fontsize=10, loc='left', pad=8)
fig.text(0.01, 0.008, 'A replay on Binance USDT perpetuals, delisted ones included, with the trader\'s own order rules, 7 bps a side and real funding; '
         'volumes known a day late.\nPast results, not a forecast.', color=TXT2, fontsize=8)
fig.subplots_adjust(left=0.065, right=0.985, top=0.945, bottom=0.095)
fig.savefig(sys.argv[3], facecolor='#ffffff')
for lab, _, s in S: print(lab, round(s.iloc[-1]), f'{(s / s.cummax() - 1).min():.0%}')
