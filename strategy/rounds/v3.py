# tenth search, step 3: the model's predictions as a long/short book, traded every 4 hours or once a day, filled an hour late, after costs, 2021-07..2023-12. usage: v3.py NAME[+NAME..] ...
import sys, numpy as np, pandas as pd, relearn as RL, ml as M, engine as E, old as O
A, C = "2021-07-01", "2024-01-01"; G = {}
def grid(end=C, step=4):
    g = M.load(end, step); g["vol"] = np.sqrt(pd.DataFrame(g["rv2"]).where(pd.DataFrame(g["live"])).ewm(halflife=20 * g["k"], min_periods=7 * g["k"]).mean() * g["k"]).clip(lower=.01); r = g["lc"].diff(); m = r[g["btc"]]; k = g["k"]; g["beta"] = r.ewm(halflife=30 * k, min_periods=15 * k).cov(m).div(m.ewm(halflife=30 * k, min_periods=15 * k).var(), axis=0).clip(.2, 2.5).fillna(1.); G.update(g); return G
def spread(p, Z): x = np.full((G["T"], len(G["syms"])), np.nan); ix = {s: i for i, s in enumerate(G["syms"])}; c = np.array([ix.get(s, -1) for s in Z["syms"]])[Z["ci"]]; g = (Z["ti"] + 1) // G["step"] - 1; k = (c >= 0) & (g < G["T"]) & np.isfinite(p) & ((Z["ti"] + 1) % G["step"] == 0); x[g[k], c[k]] = p[k]; return x
def book(x, q=.4, smooth=2., day=False):
    U = np.isfinite(x) & G["tradable"]; w = M.book(G, U, x, q, smooth)
    if day: j = np.arange(len(w)) // G["k"] * G["k"] - 1; w = np.where((j >= 0)[:, None], w[np.maximum(j, 0)], 0)       # only the 00:00 decision, held all day
    return M.vt(G, w, .4, max_gross=3., max_w=.25, max_short=.05)
def show(tag, w, a=A, b=C):
    o = []
    for m in (1., 2.): s = M.sim(G, w, mult=m); d = (1 + pd.Series(s["net"], G["t"])).resample("D", closed="left").prod() - 1; d = d[a:b][:-1]; o.append(d); tn = s["turn"][(G["t"] >= a) & (G["t"] < b)].mean() * G["k"]
    x = o[0]; e = np.cumprod(1 + x.values); hy = " ".join(f"{O.sr(x[f'{y}-01-01':f'{y}-12-31']):+.1f}" for y in range(int(a[:4]), int(b[:4]) + (b[5:7] != "01"))); print(f"{tag:52s} SR {O.sr(x):.2f} ({hy}), 2x costs {O.sr(o[1]):.2f} | {e[-1] ** (30.4375 / len(x)) - 1:+.1%}/mo fall {(e / np.maximum.accumulate(np.r_[1, e])[1:] - 1).min():.0%} | traded {tn:.2f} a day", flush=True); return x
if __name__ == "__main__":
    grid(); z = np.load(f"{RL.D}/relearn_2024-01-01.npz", allow_pickle=True); Z = {k: z[k] for k in ("ti", "ci", "syms", "vol")}; R = {}
    for n in sys.argv[1:]:
        p = sum(RL.zr(np.load(f"{RL.D}/v2_{q}.npy"), Z["ti"]) for q in n.split("+")); x = spread(p, Z)
        for sm in (.5, 1., 2., 4.): R[n, sm] = show(f"{n}, smooth {sm:g} d, every 4 h", book(x, .4, sm))
        show(f"{n}, smooth 2 d, once a day", book(x, .4, 2., True)); show(f"{n}, smooth 2 d, outer 80%", book(x, .2, 2.)); show(f"{n}, smooth 2 d, outer 40%", book(x, .6, 2.))
    z = pd.read_pickle(f"{RL.D}/u8_book_new.pkl")[1][A:"2023-12-31"]; print("the app's book, tuned on these years:", f"SR {O.sr(z):.2f}", " ".join(f"{O.sr(z[str(y)]):+.1f}" for y in (2021, 2022, 2023)), "| correlation with the first:", round(np.corrcoef(z.values[2:], R[sys.argv[1], 2.].reindex(z.index).fillna(0).values[1:-1])[0, 1], 2))
