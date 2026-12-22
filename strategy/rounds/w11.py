# eleventh search: trade a mix of stored forecasts. usage: w11.py [uni=wide] [kap=1.5,2] [corr=0,.3] [by=0] NAME+NAME ...   (NAME@wide: a forecast made on the wide table)
import sys, os, numpy as np
o = {a.split("=")[0]: a.split("=")[1] for a in sys.argv[1:] if "=" in a}; os.environ["UNI"] = o.get("uni", "")
import engine2 as E2, rounds.w3 as W3, rounds.w2 as W2
from rounds.w2 import A, B, D
T = {}
def tab(tag):
    if tag not in T: z = np.load(f"{D}/w2_{B}{tag}.npz", allow_pickle=True); T[tag] = {k: z[k] for k in ("ti", "ci", "syms", "vol")}
    return T[tag]
def grid_of(G, name):      # one forecast as [hour, coin], in the coin's usual sizes over a day
    n, _, u = name.partition("@"); tag = f"_{u}" if u else ""; p = E2.onto(G, tab(tag), np.load(f"{D}/w2_{n}{tag}.npy")); return p * share(G) if n[0] == "e" else p      # forecasts of what goes beyond the peers, back in the coin's own size
SH = {}
def share(G):
    if "x" not in SH: SH["M"] = E2.corrs(G, s=.4, low=.08); SH["x"] = E2.own(SH["M"], G["U"])
    return SH["x"]
def blend(G, spec):      # "a+b": plain mean; "a+b/c": the mean of the two groups, the second brought to the first's size
    g = [np.mean([grid_of(G, n) for n in s.split("+")], 0) for s in spec.split("/")]; s0 = np.nanstd(g[0][G["U"]]); return np.mean([x * (s0 / np.nanstd(x[G["U"]])) for x in g], 0)
def quality(G, p, k4=True):      # rank correlation with what followed, over the coins that G trades
    U = G["U"].copy(); U[(np.arange(len(U)) + 1) % 4 != 0] = False; out = []
    import pandas as pd
    for H in (4, 12, 24, 48):
        y = np.full(p.shape, np.nan); y[:-H] = G["pf"][H:] / G["pf"][:-H] - 1; y = y / (G["vol"] / 24 ** .5 * H ** .5); m = np.nanmean(np.where(U, y, np.nan), 1); y = y - G["beta"] * m[:, None]; ok = U & np.isfinite(p) & np.isfinite(y); a, b = pd.DataFrame(np.where(ok, p, np.nan)).rank(axis=1, pct=True).values, pd.DataFrame(np.where(ok, y, np.nan)).rank(axis=1, pct=True).values; a = a - np.nanmean(a, 1)[:, None]; b = b - np.nanmean(b, 1)[:, None]; c = np.nansum(a * b, 1) / np.sqrt(np.nansum(a * a, 1) * np.nansum(b * b, 1)); out.append(np.nanmean(c[(ok.sum(1) > 9)]))
    return " ".join(f"{x:.4f}" for x in out)
if __name__ == "__main__":
    G = W3.setup(); W3.B = B
    for spec in [a for a in sys.argv[1:] if "=" not in a]:
        p = blend(G, spec); print(f"{spec[:70]} | ranks 4, 12, 24, 48 h: {quality(G, p)}", flush=True); mu, U, v = E2.neutral(G, p * G["vol"])
        for cs in map(float, o.get("corr", "0").split(",")):
            for kap in map(float, o.get("kap", "1.5").split(",")): W3.show(f"  x{kap:g}{f' corr {cs:g}' if cs else ''}", E2.build(G, mu, v, U, 4, kap, E2.corrs(G, s=cs) if cs else None), 4, bool(int(o.get("half", 1))))
