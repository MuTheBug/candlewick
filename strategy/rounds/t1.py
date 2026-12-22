# eighth search, A1: the 50 settings as they are, funding off, on the old years (DATA=data/old0) or on 2020-2026; and their two halves
import sys, numpy as np, old as O, engine as E
if __name__ == "__main__":
    R = O.books({"both": O.NOFUND, "ranking": {**O.NOFUND, **O.RANK}, "trend": O.TREND}, workers=int(sys.argv[1])); np.savez_compressed(f"{E.D}/nofund.npz", **R)
    if O.OLD: np.savez_compressed(f"{E.D}/bybit_w0.npz", W0=R["both"])
    O.init(); print("2017-12..2020-06, first half, second half" if O.OLD else "2020-07..2026-11, to 2024, 2025-26")
    for k, w in R.items():
        W = O.fin(w)
        for m in (1., 2.): s = E.simulate(O.D.P, W, band=.2, cost_mult=m); O.line(f"{k}{', 2x costs' if m > 1 else ''}", s["net"])
        g = E.simulate(O.D.P, W, band=.2, cost_mult=0.); O.line(f"{k}, no costs", g["net"])
