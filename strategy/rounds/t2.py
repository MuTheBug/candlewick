# eighth search, A2: the short guard on the old years, one trading hour (DATA=data/old<0|8|16>)
import sys, numpy as np, pandas as pd, old as O, overlay as V, engine as E, os
if __name__ == "__main__":
    f = f"{E.D}/bybit_w0.npz"
    if not os.path.exists(f): np.savez_compressed(f, W0=O.books({"b": O.NOFUND}, workers=1, n=1)["b"])
    D = O.D; V.init(None); print(f"== days end at {E.D[-2:].replace('d', '')}:00: all, first half, second half")
    for m in (1., 2.):
        for k in ((None, 2.) if m > 1 else (None, 1.5, 2., 2.5, 3.)):
            x = V.run(cut=k is not None, k=k or 9., mult=m, slip=2.)[0]; O.line(f"{'no guard' if k is None else f'guard {k}'}{', 2x costs' if m > 1 else ''}", x)
            if m == 1: h = O.held(x); np.savez(f"{E.D}/guard_{k}.npz", x=x)
    x = V.run(cut=True, k=2., delay=0)[0]; O.line("guard 2.0, closed at once (the app)", x)
    r = [V.run(cut=True, k=2., rnd=s)[0] for s in range(1, 6)]; print("same number of shorts closed at the same hours, coins at random, 5 draws: Sharpe", [round(O.sr(O.held(y)[O.A0:"2020-06-30"]), 2) for y in r])
