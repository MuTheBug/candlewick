# The panel's daily market-buy volumes against Binance's own daily candle files.
#   python3 -I flow_raw.py <panel dir> <empty download dir>
import csv, io, os, subprocess, sys, zipfile
import numpy as np
panel, d = sys.argv[1:3]; os.makedirs(d, exist_ok=True); syms = open(f'{panel}/symbols.txt').read().split(); g = np.random.default_rng(5)
qv, tb = (np.load(f'{panel}/{k}.npy', mmap_mode='r') for k in ('qv', 'tbq')); picks = []
while len(picks) < 24:
    s = syms[g.integers(len(syms))]; y, m = int(g.integers(2021, 2027)), int(g.integers(1, 12)); a = int((np.datetime64(f'{y}-{m:02d}-01') - np.datetime64('2020-01-01')).astype(int))
    if np.isfinite(np.asarray(qv[a * 24:(a + 28) * 24, syms.index(s)])).mean() > 0.99: picks.append((s, y, m, a))
u = [f'https://data.binance.vision/data/futures/um/monthly/klines/{s}/1d/{s}-1d-{y}-{m:02d}.zip' for s, y, m, _ in picks]
subprocess.run(['curl', '-sS', '--fail', '--parallel', '--parallel-max', '8', '--max-time', '60'] + sum([['-o', f'{d}/{k}.zip', x] for k, x in enumerate(u)], []), check=False)
n = 0; worst = 0.0
for k, (s, y, m, a) in enumerate(picks):
    if not os.path.exists(f'{d}/{k}.zip'): print('no file', s, y, m); continue
    t = io.TextIOWrapper(zipfile.ZipFile(f'{d}/{k}.zip').open(f'{s}-1d-{y}-{m:02d}.csv')); rows = [r for r in csv.reader(t) if r and r[0].isdigit()]; j = syms.index(s)
    for r in rows:
        i = int(int(r[0]) // 86400000 - 18262); q, b = float(r[7]), float(r[10]); x = np.asarray(qv[i * 24:i * 24 + 24, j], dtype=np.float64).sum(), np.asarray(tb[i * 24:i * 24 + 24, j], dtype=np.float64).sum()
        if q > 0 and np.isfinite(x[0]): n += 1; worst = max(worst, abs(x[0] / q - 1), abs(x[1] / b - 1) if b > 0 else 0)
print(f'{n} coin-days of {len(picks)} random coin-months: largest difference in volume or market buys {worst:.3%}')
