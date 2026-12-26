# The coins of the ORB study: every symbol that was among the 10 most traded Binance USDT-M
# perpetuals in any month from 2020-02 to 2026-12, by the quote volume of the 30 days before the
# month (delisted coins included). Writes <out dir>/symbols.txt for dl5m.py.
#
#   python3 -I coins.py <1h panel dir (symbols.txt, qv.npy)> <out dir>
import datetime as dt, os, sys
import numpy as np

P, out = sys.argv[1], sys.argv[2]
T0 = 1577836800  # 2020-01-01, the panel's first hour
syms = [l.strip() for l in open(os.path.join(P, 'symbols.txt'))]
qv = np.load(os.path.join(P, 'qv.npy'), mmap_mode='r')
u = set()
for m in range(1, 84):
    s = int((dt.datetime(2020 + m // 12, m % 12 + 1, 1, tzinfo=dt.timezone.utc).timestamp() - T0) // 3600)
    v = np.nan_to_num(np.asarray(qv[max(0, s - 720):s], float)).sum(0)
    u.update(np.argsort(-v)[:10].tolist())
os.makedirs(out, exist_ok=True)
open(os.path.join(out, 'symbols.txt'), 'w').write('\n'.join(sorted(syms[i] for i in u)) + '\n')
print(len(u), 'coins')
