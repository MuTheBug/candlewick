# ninth search, building years only: an unselected book (150 random settings) as the anchor, so nothing in the yardstick was picked on these years. Sleeves are added for what they bring beyond it
import numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, multiprocessing as mp
from rounds.t5 import F, sim, vt
from rounds.u2 import show, score, END
def beyond(H, book, alive, hl, muB=2., shrink=.5, start="2020-07-01"):      # {month: sleeve weights per unit of the book}; the book is always held, a sleeve must pay for its overlap with it
    R = {}; J = H.copy(); J["book"] = book.reindex(H.index)
    for day in pd.date_range(start, H.index[-1], freq="MS"):
        on = alive(day); mu, C = Sp.record(J, day, hl); c = C[:-1, -1]; Q = (1 - shrink) * C[:-1, :-1] + shrink * np.eye(len(C) - 1); R[day] = np.where(on, Sp.best(np.where(on, mu[:-1] - muB * c, -9), Q), 0) / muB
    return pd.DataFrame(R, H.columns).T
def job(a): tag, W, b = a; return show(tag, F(W), b)
if __name__ == "__main__":
    Sl.start(END); z, X = Sl.load(END); nm = list(z["names"]); H, fam = Sp.history(END); H = H["2017-08-19":]; al = Sp.aliver(END); fair = np.load(f"{E.D}/core_{END}_random.npz")["W0"]; m, a0 = vt(fair, .2), vt(O.D.W0, .2); b, ba = sim(F(m)), sim(F(a0)); old = pd.Series(np.load("data/old0/core_ret.npy"), pd.date_range("2017-08-19", periods=len(np.load("data/old0/core_ret.npy"))))[:"2020-06-30"]; J = [("unselected book (150 random settings)", m, ba), ("the app's book (tuned on these years)", a0, b)]
    for hl in (1., 3.):
        A = beyond(H, pd.concat([old, O.held(b)["2020-07-01":]]), al, hl); s = Sp.total(X, nm, A); J += [(f"unselected + sleeves, record {hl:.0f}y", m + s, b), ("  same, half size", m + .5 * s, b), ("  sleeves alone", s, b)]
        if hl == 3: k = A.mean().sort_values(ascending=False); print("held most on average (risk per unit of the book's):", k.head(14).round(2).to_dict(), "| all sleeves together", round(float(A.sum(axis=1).mean()), 2)); t = A.T.groupby(fam).sum().T; print("by family:", t.mean().round(2).to_dict())
        A = beyond(H, pd.concat([old, O.held(ba)["2020-07-01":]]), al, hl); s = Sp.total(X, nm, A); J += [(f"app's book + sleeves, record {hl:.0f}y", a0 + s, ba), ("  same, half size", a0 + .5 * s, ba)]
    one = pd.DataFrame(1., pd.date_range("2020-01-01", END, freq="MS"), nm)
    for f in Sl.FAM: s = vt(Sp.total(X, nm, one, (f,), list(z["fam"])), .2); J.append((f"unselected book + a quarter in {f}", .75 * m + .25 * np.nan_to_num(s), b))
    with mp.get_context("fork").Pool(3) as p: [print(r, flush=True) for r in p.imap(job, J)]
