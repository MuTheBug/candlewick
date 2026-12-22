# eleventh search: who loses the money when the small coins are traded as well? profit by coin, side, size of coin and month
import os, sys
os.environ["UNI"] = "wide"
import numpy as np, pandas as pd, engine2 as E2, rounds.w3 as W3, rounds.w11 as W11
from rounds.w2 import A, B
G = W3.setup(); p = W11.blend(G, "q12@wide+q24@wide+q48@wide+e12@wide+e24@wide"); mu, U, v = E2.neutral(G, p * G["vol"]); e = E2.build(G, mu, v, U, 4, 1.5); h = np.zeros_like(e); cur = np.zeros(e.shape[1])
for t in range(len(e)):
    if (t + 1) % 4 == 0: cur = e[t]
    h[t] = cur
c = np.abs(np.diff(e, axis=0, prepend=0)) * G["cost"]; c[(np.arange(len(e)) + 1) % 4 != 0] = 0; pnl = h * (G["r"] - G["pay"]) - c; m = (G["t"] >= A) & (G["t"] < B); y = G["t"].year.values; syms = np.array(G["syms"]); adv = G["adv"]; rk = np.where(G["U"], (-np.where(G["U"], adv, -np.inf)).argsort(1).argsort(1), 999)
for yr in (2021, 2022, 2023):
    q = m & (y == yr); s = pd.Series(pnl[q].sum(0), syms).sort_values(); print(yr, "sum", round(pnl[q].sum(), 2), "| longs", round(np.where(h > 0, pnl, 0)[q].sum(), 2), "shorts", round(np.where(h < 0, pnl, 0)[q].sum(), 2), "| by rank of turnover 0-20, 20-50, 50-100, 100-200:", " ".join(f"{pnl[q][(rk[q] >= a) & (rk[q] < b)].sum():.2f}" for a, b in ((0, 20), (20, 50), (50, 100), (100, 200))), "| cost", " ".join(f"{c[q][(rk[q] >= a) & (rk[q] < b)].sum():.2f}" for a, b in ((0, 20), (20, 50), (50, 100), (100, 200)))); print("   worst", " ".join(f"{k} {x:.2f}" for k, x in s.head(10).items()), "| best", " ".join(f"{k} {x:.2f}" for k, x in s.tail(6).items()))
mm = pd.Series(pnl.sum(1), G["t"])[m].resample("MS").sum(); print("months", " ".join(f"{k.strftime('%y-%m')} {x:+.2f}" for k, x in mm.items())); d = pd.DataFrame(pnl, G["t"], syms)[m].resample("D").sum().stack().sort_values(); print("worst coin-days:", ", ".join(f"{i[0].date()} {i[1]} {x:.3f}" for i, x in d.head(14).items()))
