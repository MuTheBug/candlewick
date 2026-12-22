# eleventh search: one optimiser for both. The daily book's targets become a forecast of their own (what it wants to hold = what it expects), added to the engine's; only the sum is traded.
# usage: w15.py SPEC share,share,... [kap]
import sys, numpy as np, engine2 as E2, rounds.w3 as W3, rounds.w11 as W11
from rounds.w2 import A, B
G = W3.setup(); p = W11.blend(G, sys.argv[1]); mu, U, v = E2.neutral(G, p * G["vol"]); kap = float(sys.argv[3]) if len(sys.argv) > 3 else 1.5; g = 20.
e = E2.build(G, mu, v, U, 4, kap); W3.show("engine, then half and half", e, 4)
# the cost is weighed against the engine's own forecast, not its share
# size of each side when alone: the engine's wish without costs is mu / (g v^2); its volatility scale k(t) and the book's own scale make them comparable
raw = np.where(U, mu / (g * v ** 2), 0.); ke = E2.scale(G, raw); kb = E2.scale(G, G["bk"])
for a in map(float, sys.argv[2].split(",")):
    want = np.where(ke[:, None] > 0, G["bk"] * (kb / np.maximum(ke, 1e-9))[:, None], 0.); UU = (U | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.); m = (1 - a) * np.where(U, mu, 0.) + a * g * vv ** 2 * want
    W3.show(f"one optimiser, book {a:.0%}", E2.build(G, m, vv, UU, 4, kap * (1 - a)), 4, False)
