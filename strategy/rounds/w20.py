# eleventh search: the final trading module on forecasts of the building years. usage: w20.py [kap=1,1.5] [share=.35,.5] [kb=1,0] SPEC ...   SPEC: names of s2_2024-01-01_<name>.npy, "+" inside a group, "/" between groups
import sys, numpy as np, engine2 as E2, second_trade as ST, rounds.w11 as W11, rounds.w2 as W2
A, B = "2021-07-01", "2024-01-01"; o = {a.split("=")[0]: a.split("=")[1] for a in sys.argv[1:] if "=" in a}; fl = lambda k, d: [float(x) for x in o.get(k, d).split(",")]
G = ST.grid(B); bk = ST.book(G)
def show(tag, w):
    d, s = ST.daily(G, w, 1., A, B); d2, _ = ST.daily(G, w, 2., A, B); E2.say(tag, d, s, G, A, B, d2); return d
if "old" in o: Z = W11.tab(""); e = np.load(f"{E2.D}/relearn_{B}.npz", allow_pickle=True); from rounds.v7 import mixed; w, eng = ST.app(G, bk, E2.onto(G, {k: e[k] for k in ("ti", "ci", "syms")}, mixed())); show("the app as it is", w); show("  its engine alone", eng)
if "rows" not in globals(): z = np.load(f"{E2.D}/s2_{B}_rows.npz", allow_pickle=True); rows = {k: z[k] for k in ("ti", "ci", "syms")}
for spec in [a for a in sys.argv[1:] if "=" not in a]:
    p = W11.blend(G, spec[4:]) if spec.startswith("w11:") else E2.onto(G, rows, np.mean([np.mean([np.load(f"{E2.D}/s2_{B}_{n}.npy") for n in g.split("+")], 0) for g in spec.split("/")], 0)); print(f"{spec[:60]} | ranks 4, 12, 24, 48 h: {W11.quality(G, p)} | spread {np.nanstd(p[G['U']]):.4f}", flush=True)
    for sh in fl("share", "0.5"):
        for kap in fl("kap", "1.5"):
            for kb in fl("kb", "1"): show(f"  book {sh:.0%} x{kap:g}{'' if kb else ' book as it is'}", ST.second(G, bk, p, sh, kap, bool(kb)))
