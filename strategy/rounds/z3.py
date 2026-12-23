# fourteenth search, idea 3, first look: do the second engine's kind of forecasts earn more when they are looked at every hour, at limit-order costs, and what do 4- and 8-hour forecasts add? On the app's 100 coins, stored hourly forecasts of the eleventh search. usage: z3.py
import os, sys, numpy as np, pandas as pd, engine2 as E2, second_trade as ST, rounds.w3 as W3, rounds.w11 as W11, rounds.y1 as Y1
from rounds.w2 import A, B
SLOW = "q12+q24+q48+e12+e24+e48+c24+ec24+q12@wide+q24@wide+q48@wide+e12@wide+e24@wide/nd1_12+nd1_24+nd1_48+ed1_12+ed1_24+ed1_48"
if __name__ == "__main__":
    G = W3.setup(); bk = G["bk"]; P = Y1.costs(G); slow = W11.blend(G, SLOW); f4 = W11.blend(G, "small4+h4/nd1_4+ed1_4"); f8 = W11.blend(G, "small8+h8/nd1_8+ed1_8"); J = []; print("ranks 4, 12, 24, 48 h: slow", W11.quality(G, slow), "| 4 h", W11.quality(G, f4), "| 8 h", W11.quality(G, f8), "| spread", [round(float(np.nanstd(x[G["U"]])), 3) for x in (slow, f4, f8)], flush=True)
    for step in (4, 2, 1):
        for kap in (.7, 1.): J.append((f"slow, every {step} h, x{kap:g}", lambda step=step, kap=kap: ST_(G, bk, slow, step, kap), step))
        for a4, a8 in ((.1, .1), (.2, .2), (.33, .33)): J.append((f"slow + {a4:g} of 4 h + {a8:g} of 8 h, every {step} h, x0.7", lambda step=step, a4=a4, a8=a8: ST_(G, bk, slow + a4 * f4 + a8 * f8, step, .7), step))
    def ST_(G, bk, p, step, kap, share=.5):
        mu, U, v = E2.neutral(G, np.where(G["U"], p, np.nan) * G["vol"]); ke = E2.scale(G, np.where(U, mu / (ST.RISK * v ** 2), 0.)); want = np.where(ke[:, None] > 0, bk / np.maximum(ke, 1e-9)[:, None], 0.); ok = (U | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); return E2.build(G, (1 - share) * np.where(U, mu, 0.) + share * ST.RISK * vv ** 2 * want, vv, ok, step, kap * (1 - share))
    from multiprocessing import get_context
    global _J; _J = lambda i: Y1.show(J[i][0], G, J[i][1](), P, J[i][2])
    def do(i): return _J(i)
    globals()["do"] = do
    with get_context("fork").Pool(4) as Q: Q.map(do, range(len(J)), chunksize=1)
