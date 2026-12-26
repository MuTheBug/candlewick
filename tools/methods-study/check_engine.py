# Compares the study's simulator with the app's engine, trade by trade.
#   python3 check_engine.py <panel dir> <funding dir> <engine_check binary> <work dir>
import os, subprocess, sys
import numpy as np
import bars, methods
from core import simulate

panel, fund, exe, work = sys.argv[1:5]
P = bars.open_panel(panel)
PICK = [('SMC/ICT', 'sweep'), ('Dow', 'higher low'), ('Gann', 'hilo activator'), ('Harmonics', 'any, D confirmed'),
        ('Market profile', 'failed auction'), ('Point & figure', 'double top')]
print(f"{'coin':10s} tf mode   trades  same bar  same exit  mean |dR|   max |dR|   mean R engine / study")
for sym in ('BTCUSDT', 'SOLUSDT', 'DOGEUSDT'):
    H = bars.Hours(panel, fund, P['syms'].index(sym))
    for tf in (4, 24):
        B = bars.Bars(H, tf); X = methods.Ctx(B, H, None); n = B.n
        S, _ = methods.signals(X, 0)
        sets = []
        for m, nm in PICK:
            L, xs = [(l, x) for a, b, l, x in S if (a, b) == (m, nm)][0]
            i, d, st, tg = L[:4]; ok = np.isfinite(X.at[i]); i, d, st, tg = i[ok], d[ok], st[ok], tg[ok]
            near = d * (B.c[i] - st) < X.at[i]
            st = np.where(near, B.c[i] - d * X.at[i], st)
            sets.append((i, d, st, tg, xs))
        f = np.load(f'{fund}/{sym}.npz'); ft = np.round(f['t'] / 3600) * 3600
        path = os.path.join(work, 'chk.bin')
        with open(path, 'wb') as w:
            np.array([n, len(sets), len(ft)], float).tofile(w)
            np.concatenate([bars.T0 + B.hour * 3600.0, B.o, B.h, B.l, B.c, B.v]).tofile(w)
            np.concatenate([ft, f['r']]).tofile(w)
            for i, d, st, tg, xs in sets:
                for v in (d, st, tg):
                    a = np.full(n, np.nan) if v is not d else np.zeros(n)
                    a[i] = v; a.astype(float).tofile(w)
                xs.astype(float).tofile(w)
        E = {}
        for ln in subprocess.run([exe, path], capture_output=True, text=True, check=True).stdout.split('\n'):
            if ln:
                s, md, b, sd, r, x, why = ln.split()
                E.setdefault(int(md), {})[(int(s), int(b))] = (float(r), int(x), why)
        for mode in range(4):
            G = {}
            for s, (i, d, st, tg, xs) in enumerate(sets):
                if mode == 0:
                    k = np.isfinite(tg); i, d, st, tg = i[k], d[k], st[k], tg[k]
                log = np.zeros((len(i), 5)); cells = np.zeros((84, 2, 3, 2, 2, 6)); z = np.zeros(len(i))
                m = simulate(B.o, B.h, B.l, B.c, X.at, B.FA, B.FM, np.ones(n, bool), B.top, X.side200, B.month, i, d, st, tg, z,
                             z.astype(np.int64), mode, xs, 1.0, 30, 1, cells, log)
                for r in log[:m]: G[(s, int(r[0]))] = (r[2], int(r[4]))
            e = E.get(mode, {}); both = [k for k in G if k in e]
            dr = np.array([abs(G[k][0] - e[k][0]) for k in both if e[k][2] != 'end'])
            sx = np.mean([G[k][1] == e[k][1] for k in both])
            print(f'{sym:10s} {tf:2d} {mode}  {len(e):5d} {len(G):5d}  {len(both) / max(1, len(e)):7.1%}  {sx:8.1%}  {dr.mean():9.5f}  {dr.max():9.5f}   '
                  f'{np.mean([v[0] for v in e.values()]):+.4f} / {np.mean([v[0] for v in G.values()]):+.4f}')
