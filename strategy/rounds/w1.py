# eleventh search, step 0: the tenth's engine on the hourly simulator. Same numbers as the old one? What do fills at the minute price make of it?
import sys, numpy as np, pandas as pd, engine2 as E2, relearn as RL
from rounds.v7 import mixed
A, B = "2021-07-01", "2024-01-01"
if __name__ == "__main__":
    G = E2.grid(B); print("coins", len(G["syms"]), "| hours in the universe with a minute price:", f"{G['have'][1:][G['U'][:-1]].mean():.2%}"); z = np.load(f"{RL.D}/relearn_{B}.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms", "vol")}; mu, U, v = E2.neutral(G, E2.onto(G, Z, mixed() * Z["vol"] * 24 ** .5)); no = np.zeros((0, 1, 1), np.float32); bk = E2.book(G); R = {}
    late = {**G, "pf": np.vstack([G["c"][1:], G["c"][-1:]])}; late["r"] = np.zeros_like(G["r"]); late["r"][:-1] = np.nan_to_num(late["pf"][1:] / late["pf"][:-1] - 1); late["pay"] = np.vstack([G["pay"][1:], G["pay"][-1:]]); now = {**G, "pf": G["c"]}; now["r"] = np.zeros_like(G["r"]); now["r"][:-1] = np.nan_to_num(np.where(np.isfinite(G["c"][1:]), G["c"][1:], G["c"][:-1]) / G["c"][:-1] - 1)
    for nm, g in (("filled an hour late", late), ("filled at the hour's close", now), ("filled two minutes later", G)):
        w = E2.raw(mu, v, g["cost"].astype(float), g["r"], U, no, 1, 1.5, 20., 4, 0, 1); e = E2.sized(g, w); s, s2 = E2.sim(g, e, step=4), E2.sim(g, e, 2., step=4); E2.say(f"engine, {nm}", E2.day(g, s["net"], A, B), s, G, A, B, E2.day(g, s2["net"], A, B))
        m = E2.sized(g, .5 * bk + .5 * e); s, s2 = E2.sim(g, m, step=4), E2.sim(g, m, 2., step=4); E2.say(f"  half and half, {nm}", E2.day(g, s["net"], A, B), s, G, A, B, E2.day(g, s2["net"], A, B))
