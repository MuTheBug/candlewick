# eighth search, B: each new idea alone at 20% volatility, before and after costs. On the old years this chooses; on 2020-2026 it may only be run after that
import sys, numpy as np, old as O, newsig as N, engine as E
if __name__ == "__main__":
    O.init(); X, U = N.scores(); W = {k: N.ranked(v, U) for k, v in X.items()}; W["alts against BTC"] = N.altbtc(); np.savez_compressed(f"{E.D}/newsig.npz", **W); G = np.load(f"{E.D}/nofund.npz") if O.OLD else {"both": np.load(f"{E.D}/bybit_w0.npz")["W0"]}; bk = E.simulate(O.D.P, O.fin(G["both"]), band=.2)["net"]; ok = []
    m = lambda x, s: O.sr(O.held(x)[s[0]:s[1]][:-1])
    for k, w in W.items():
        g, c = (E.simulate(O.D.P, w, band=.2, cost_mult=q) for q in (0., 1.)); a = [m(g["net"], s) for s in O.SPAN]; b = [m(c["net"], s) for s in O.SPAN]; h = O.held(c["net"])[O.SPAN[0][0]:O.SPAN[0][1]]; q = O.held(bk)[O.SPAN[0][0]:O.SPAN[0][1]]; p = a[0] >= .6 and min(a[1:]) > 0; ok += [k] * int(p)
        print(f"{k:18s} before costs {a[0]:+.2f} (halves {a[1]:+.2f} {a[2]:+.2f}) | after costs {b[0]:+.2f} (by year {' '.join(f'{v:+.1f}' for v in O.yearly(c['net']))}) | turnover a day {c['turn'][150:].mean():.2f} | correlation with the book {np.corrcoef(h, q)[0, 1]:+.2f} | {'PASS' if p else 'fail'}", flush=True)
    print("passed:", ok)
