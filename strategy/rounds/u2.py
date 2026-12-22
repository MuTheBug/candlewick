# ninth search, building years only (2020-07..2023-12; nothing later is loaded): the split rules, with and without correlation-aware rankings
import sys, numpy as np, pandas as pd, old as O, engine as E, sleeves as Sl, split as Sp, multiprocessing as mp
from rounds.t5 import F, sim
END = "2024-01-01"; Y = (("2020-07-01", "2020-12-31"), ("2021-01-01", "2021-12-31"), ("2022-01-01", "2022-12-31"), ("2023-01-01", "2023-12-31"))
def score(x): h = O.held(x); y = [O.sr(h[a:b]) for a, b in Y]; return np.mean(y) - .5 * np.std(y), y
def show(tag, W, base=None):
    x, x2 = sim(W), sim(W, 2.); s, y = score(x); h = O.held(x); import trades as Tr; r = Tr.rep(h.values, h.index, "2020-07-01", END); q = f" | with the book {np.corrcoef(h['2020-07-01':], O.held(base)['2020-07-01':])[0, 1]:.2f}" if base is not None else ""
    return f"{tag:44s} score {s:.2f} | Sharpe {r['sharpe']:.2f} ({' '.join(f'{v:+.1f}' for v in y)}), 2x costs {O.sr(O.held(x2)['2020-07-01':]):.2f} | {r['month']:+.1%}/mo, worst {r['worst']:+.0%}, fall {r['dd']:.0%}{q}"
def job(a):
    tag, M, aw = a
    if aw is None: W = Sp.total(X, nm, M)
    else: W = Sp.aware(Sp.total(X, nm, M, Sp.RANKED, fm), aw) + Sp.total(X, nm, M, ("trend", "market", "events"), fm)
    return show(tag, F(W), base)
if __name__ == "__main__":
    Sl.start(END); z, X = Sl.load(END); nm, fm = list(z["names"]), list(z["fam"]); H, fam = Sp.history(END); al = Sp.aliver(END); base = sim(O.fin(O.D.W0)); print(show("the app's book (tuned on these years)", O.fin(O.D.W0)))
    MM = {k: Sp.months(H["2017-08-19":], fam, al, *a) for k, a in Sp.RULES.items()}; MM = {k: m["2020-07-01":] for k, m in MM.items()}; MM["mean of the five"] = sum(m for m in MM.values()) / 5; J = [(k + (", correlation-aware" if a else ""), m, a) for k, m in MM.items() for a in (None, .5)]
    with mp.get_context("fork").Pool(3) as p: [print(r, flush=True) for r in p.imap(job, J)]
    m = MM["mean of the five"]; print("\nrisk by family, mean of the five:", {f: round(float((m.loc[:, [c for c in m if fam[c] == f]].sum(axis=1) / m.sum(axis=1)).mean()), 2) for f in Sl.FAM}); o = MM["optimiser 1y"]; print("optimiser 1y holds", (o > 1e-6).sum(axis=1).mean().round(1), "sleeves; largest in January 2023:", (o.loc["2023-01-01"] / o.loc["2023-01-01"].sum()).sort_values(ascending=False).head(8).round(2).to_dict())
