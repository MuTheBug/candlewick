# ninth search, building years only: the app's book as the anchor, sleeves added for what they bring beyond it; how much of the risk they get
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, multiprocessing as mp
from rounds.t5 import F, sim, vt
from rounds.u2 import show, END
MUB = 2.0      # the book's Sharpe outside the years it was tuned on (2017-2020: 1.8, 2024-2026: 2.05), known before
def anchored(H, book, alive, hl, shrink=.5, worth=2., prior=.25):      # {month: sleeve weights per unit of the book}, best mix with the book held
    R = {}; Sp.WORTH, Sp.PRIOR = worth, prior; J = H.copy(); J["book"] = book.reindex(H.index)
    for day in pd.date_range("2020-07-01", H.index[-1], freq="MS"):
        on = np.r_[alive(day), True]; mu, C = Sp.record(J, day, hl); mu[-1] = MUB; C = (1 - shrink) * C + shrink * np.eye(len(C)) if shrink else C; w = np.where(on, Sp.best(np.where(on, mu, -9), C), 0); R[day] = w[:-1] / max(w[-1], 1e-9)
    return pd.DataFrame(R, H.columns).T
def job(a): tag, W = a; return show(tag, F(W), base)
if __name__ == "__main__":
    Sl.start(END); z, X = Sl.load(END); nm = list(z["names"]); H, fam = Sp.history(END); H = H["2017-08-19":]; al = Sp.aliver(END); m = vt(O.D.W0, .2); base = sim(O.fin(O.D.W0)); print(show("the app's book (tuned on these years)", O.fin(O.D.W0)))
    o = np.load(f"data/old0/bybit_w0.npz"); bk = pd.concat([pd.Series(np.load("data/old0/core_ret.npy"), pd.date_range("2017-08-19", periods=len(np.load("data/old0/core_ret.npy"))))[:"2020-06-30"], O.held(base)["2020-07-01":]]); J = []
    for hl in (1., 3.):
        for sh in (.5, .25): A = anchored(H, bk, al, hl, sh); s = Sp.total(X, nm, A); J += [(f"anchor, record {hl:.0f}y, shrunk {sh}", m + s)]; J += [(f"  same, sleeves at half size", m + .5 * s)] if sh == .5 else []
        if hl == 1: k = A.mean().sort_values(ascending=False); print("held most on average (per unit of the book):", k.head(12).round(2).to_dict())
    with mp.get_context("fork").Pool(3) as p: [print(r, flush=True) for r in p.imap(job, J)]
    for n, t in (("aware25", "correlation-aware, shrunk 0.25"), ("aware50", "correlation-aware, shrunk 0.5"), ("aware75", "correlation-aware, shrunk 0.75")): print(show("the app's book, " + t, O.fin(np.load(f"{E.D}/core_{END}_{n}.npz")["W0"]), base))
