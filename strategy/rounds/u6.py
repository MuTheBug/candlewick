# ninth search, building years only: two refinements of the anchored version (family record; slower trading of the sleeves), record of 3 years, half size
import numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, multiprocessing as mp
from rounds.t5 import F, sim, vt
from rounds.u2 import show, END
def job(a): tag, W, b = a; return show(tag, F(W), b)
if __name__ == "__main__":
    Sl.start(END); z, X = Sl.load(END); nm = list(z["names"]); H, fam = Sp.history(END); H = H["2017-08-19":]; al = Sp.aliver(END); old = pd.Series(np.load("data/old0/core_ret.npy"), pd.date_range("2017-08-19", periods=len(np.load("data/old0/core_ret.npy"))))[:"2020-06-30"]; J = []
    for t, w in (("unselected", np.load(f"{E.D}/core_{END}_random.npz")["W0"]), ("app's book", O.D.W0)):
        m = vt(w, .2); b = sim(F(m)); h = pd.concat([old, O.held(b)["2020-07-01":]]); J.append((t, m, b)); A, G = Sp.beyond(H, h, al), Sp.beyond(H, h, al, fam=fam); s, g = Sp.total(X, nm, A), Sp.total(X, nm, G)
        J += [(f"{t} + half the sleeves", m + .5 * s, b), ("  family record", m + .5 * g, b), ("  slower, 3 days", m + .5 * Sp.slow(s, 3), b), ("  slower, 5 days", m + .5 * Sp.slow(s, 5), b), ("  family record, slower, 3 days", m + .5 * Sp.slow(g, 3), b), ("  sleeves alone, family record", g, b)]
    with mp.get_context("fork").Pool(3) as p: [print(r, flush=True) for r in p.imap(job, J)]
    print("held most, family record:", G.mean().sort_values(ascending=False).head(12).round(2).to_dict(), "| by family", G.T.groupby(fam).sum().T.mean().round(2).to_dict())
