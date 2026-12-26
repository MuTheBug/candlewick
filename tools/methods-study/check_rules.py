# Compares the app's own detectors with the study's, bar by bar.
#   python3 check_rules.py <panel dir> <funding dir> <rules_check binary> <work dir>
import os, subprocess, sys
import numpy as np
import bars, boxes, methods
from core import profile_sessions

panel, fund, exe, work = sys.argv[1:5]
P = bars.open_panel(panel)
# rule in the app's order: (study method, setup, size); the box methods are read from boxes.py
RULES = [('Market profile', 'acceptance', None), ('Gann', 'hilo activator', 2), ('Point & figure', 'double top', 0),
         ('Point & figure', 'triple top', 0),
         ('Renko', 'brick breakout', 0), ('Renko', 'brick breakout', 1),
         ('Pitchfork', 'hagopian', 2), ('Pitchfork', 'hagopian (Schiff)', 2), ('SMC/ICT', 'choch', 0), ('SMC/ICT', 'bos', 0),
         ('SMC/ICT', 'choch', 2), ('SMC/ICT', 'bos', 2), ('VSA', 'effort and result', 0), ('Ichimoku', 'tk cross', 1)]
tot = np.zeros((len(RULES), 5))
for sym in sys.argv[5:] or ('BTCUSDT', 'ETHUSDT', 'SOLUSDT', 'DOGEUSDT', 'AAVEUSDT', 'WIFUSDT', 'PEOPLEUSDT', '1000PEPEUSDT'):
    H = bars.Hours(panel, fund, P['syms'].index(sym))
    for tf in (1, 4, 24):
        B = bars.Bars(H, tf); X = methods.Ctx(B, H, None); n = B.n
        with open(os.path.join(work, 'rules.in'), 'wb') as w:
            np.array([n], float).tofile(w); np.concatenate([bars.T0 + B.hour * 3600.0, B.o, B.h, B.l, B.c, B.v]).tofile(w)
        subprocess.run([exe, os.path.join(work, 'rules.in'), os.path.join(work, 'rules.out')], check=True)
        A = np.fromfile(os.path.join(work, 'rules.out')).reshape(len(RULES), 4, n)
        # the app sees the chart's bars only, so the study's weekly profile is rebuilt from them
        ses = ((B.day + 2) // 7).astype(np.int64); ses -= ses[0]; pr = profile_sessions(B.h, B.l, B.v, ses, int(ses[-1]) + 1, 60, 0.70)
        X.profile = lambda size: (ses, pr)
        L = {z: {(m, s): (q, x) for m, s, q, x in methods.signals(X, z)[0]} for z in range(3)}
        for r, (m, s, z) in enumerate(RULES):
            if m in ('Point & figure', 'Renko'):
                i, d, st, xs = boxes.rule(B.c, X.box * methods.BOX[z], 'breakout' if m == 'Renko' else s); tg = np.full(len(i), np.nan)
            else: (i, d, st, tg, *_), xs = L[1 if z is None else z][(m, s)]
            ok = np.isfinite(X.at[i]); i, d, st, tg = i[ok], d[ok], st[ok], tg[ok]
            near = ~(d * (B.c[i] - st) >= X.at[i]); st = np.where(near, B.c[i] - d * X.at[i], st)
            sg = np.zeros(n); sg[i] = d; a = A[r]
            if s == 'hilo activator':                     # the app's line is the state; the study's signal is its turn
                a = a.copy(); a[0] = np.where((a[0] != np.r_[0, a[0][:-1]]) & (np.r_[0, a[0][:-1]] != 0), a[0], 0); a[1] = np.nan; sg[~np.isfinite(X.at)] = 0
            if m == 'Market profile': a = a.copy(); a[0][ses < 3] = 0
            if m == 'VSA': a = a.copy(); a[0][:49] = 0      # the study waits for a 50-bar average
            same = a[0] == sg; k = i[(a[0][i] == d)]; q = np.searchsorted(i, k)
            ds = np.nanmax(np.abs(a[1][k] / st[q] - 1)) if len(k) and s != 'hilo activator' else 0.0
            dt = np.abs(a[2][k] / tg[q] - 1) if s != 'hilo activator' else np.zeros(1); dt = np.nanmax(dt) if np.isfinite(dt).any() else 0.0
            y = np.nan_to_num(np.sign(a[3])) if m in ('VSA', 'Ichimoku') else a[3]
            if m == 'Ichimoku': y = np.where(np.arange(n) < 78, xs, y)      # the study waits for the cloud
            sx = np.mean(y != xs) if m not in ('Market profile', 'Pitchfork') else 0.0
            tot[r] += len(i), (~same).sum(), 0, 0, sx * n; tot[r, 2] = max(tot[r, 2], ds); tot[r, 3] = max(tot[r, 3], dt)
print(f"{'rule':44s} signals  bars that differ  largest gap in stop / target  bars with another state")
for (m, s, z), t in zip(RULES, tot):
    print(f"{m + ' / ' + s + ('' if z is None else ' / ' + methods.SIZES[z]):44s} {t[0]:7.0f} {t[1]:17.0f}  {t[2]:.1e} / {t[3]:.1e} {t[4]:24.0f}")
