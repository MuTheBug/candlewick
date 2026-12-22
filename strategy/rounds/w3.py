# eleventh search: trade stored hourly forecasts. usage: w3.py NAME+NAME+... [NAME+...]   options as key=value first: step=1,4 kap=1.5,2 corr=0,.3 book=1
import sys, numpy as np, engine2 as E2
from rounds.w2 import table, A, B
G = {}; NO = np.zeros((0, 1, 1), np.float32); C = {}
def setup(end=B):
    if not G: G.update(E2.grid(end)); G["cost"] = G["cost"].astype(float); G["bk"] = E2.book(G)
    return G
def mu_of(Z, p): return E2.neutral(G, E2.onto(G, Z, p * Z["vol"] * 24 ** .5))
def trade(mu, v, U, step=1, kap=1.5, cs=None, g=20., sweeps=30, cost=None):
    if cs is None: w = E2.raw(mu, v, G["cost"] if cost is None else cost, G["r"], U, NO, 1, kap, g, step, 0, 1)
    else:
        if cs not in C: C[cs] = E2.corrs(G, s=cs)
        w = E2.raw(mu, v, G["cost"] if cost is None else cost, G["r"], U, *C[cs], kap, g, step, 0, sweeps)
    return E2.sized(G, w)
def show(tag, e, step=1, half=True, a=A, b=B, quiet=False):
    o = []
    for nm, w in ((tag, e), ("  half and half", E2.sized(G, .5 * G["bk"] + .5 * e) if half else None)):
        if w is None: continue
        s, s2 = E2.sim(G, w, step=step), E2.sim(G, w, 2., step=step); d, d2 = E2.day(G, s["net"], a, b), E2.day(G, s2["net"], a, b); o.append((d, d2)); quiet or E2.say(nm, d, s, G, a, b, d2)
    return o
if __name__ == "__main__":
    opt = {a.split("=")[0]: [float(x) for x in a.split("=")[1].split(",")] for a in sys.argv[1:] if "=" in a}; setup(); Z = table()
    for n in [a for a in sys.argv[1:] if "=" not in a]:
        p = np.mean([np.load(f"{E2.D}/w2_{q}.npy") for q in n.split("+")], 0); mu, U, v = mu_of(Z, p)
        for st in opt.get("step", [1.]):
            for kap in opt.get("kap", [1.5]):
                for cs in opt.get("corr", [0.]): show(f"{n[:22]} every {st:.0f} h, x{kap:g}{f', corr {cs:g}' if cs else ''}", trade(mu, v, U, int(st), kap, cs or None), int(st), bool(opt.get("book", [1.])[0]))
