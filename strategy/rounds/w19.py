# eleventh search, step 6: does the engine know when it will earn more? Expected against realised profit of the positions held, both in units of the risk taken
import sys, numpy as np, pandas as pd, engine2 as E2, rounds.w3 as W3, rounds.w11 as W11
from rounds.w2 import A, B
SPEC = "q12+q24+q48+e12+e24+e48+c24+ec24+q12@wide+q24@wide+q48@wide+e12@wide+e24@wide/nd1_12+nd1_24+nd1_48+ed1_12+ed1_24+ed1_48"
if __name__ == "__main__":
    G = W3.setup(); p = W11.blend(G, SPEC); mu, U, v = E2.neutral(G, p * G["vol"]); e = E2.build(G, mu, v, U, 4, 1.5); s = E2.sim(G, e, step=4); d = E2.day(G, s["net"], A, B); hold = np.zeros_like(e); cur = np.zeros(e.shape[1])
    for t in range(len(e)):
        if (t + 1) % 4 == 0: cur = e[t]
        hold[t] = cur
    x = pd.Series((hold * np.where(U, mu, 0.)).sum(1), G["t"]).resample("D", closed="left").mean()[d.index[0]:d.index[-1]]; tr = pd.Series(s["cost"], G["t"]).resample("D", closed="left").sum()[d.index[0]:d.index[-1]]; q = pd.DataFrame(dict(exp=x, net=d.values, cost=tr.values), d.index); q["vol"] = d.rolling(30, min_periods=10).std().shift(1).values
    print("daily: expected", q.exp.mean().round(4), "realised before costs", (q.net + q.cost).mean().round(4), "| correlation by day", q.exp.corr(q.net).round(3), "| by week", q.exp.resample("W").mean().corr(q.net.resample("W").mean()).round(3), "| by month", q.exp.resample("MS").mean().corr(q.net.resample("MS").mean()).round(3))
    g = pd.qcut(q.exp, 5, labels=False); print("fifths of expected profit a day:", " | ".join(f"exp {a.exp.mean():.4f} net {a.net.mean():.4f} sd {a.net.std():.4f} yearly Sharpe {a.net.mean() / a.net.std() * 365 ** .5:.1f}" for _, a in q.groupby(g)))
    rel = q.exp / q.exp.rolling(90, min_periods=30).mean().shift(1); g = pd.qcut(rel.dropna(), 5, labels=False); print("fifths of expected profit against its last 90 days:", " | ".join(f"net {a.net.mean():.4f} sd {a.net.std():.4f} Sharpe {a.net.mean() / a.net.std() * 365 ** .5:.1f}" for _, a in q.loc[g.index].groupby(g)))
    m = q.resample("QS").agg(dict(exp="mean", net="mean")); sd = q.net.resample("QS").std(); print("quarters: expected", " ".join(f"{a:.4f}" for a in m.exp), "\n          realised", " ".join(f"{a:.4f}" for a in m.net), "\n          Sharpe  ", " ".join(f"{a:.1f}" for a in m.net / sd * 365 ** .5))
