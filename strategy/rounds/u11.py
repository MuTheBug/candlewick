# ninth search, after its test: do sleeves that did well lately go on doing well ("factor momentum"), and does the kind of market say which sleeves pay? From the sleeves' own daily returns; weights use returns up to two days before
import numpy as np, pandas as pd, old as O, split as Sp
from rounds.u9 import rets, B
N, G = rets("net"), rets("gross"); N = N.where((N != 0).cummax()); G = G.where(N.notna()); fam = pd.Series(np.load(f"{Sp.HERE}/data/pool_all.npz", allow_pickle=True)["fam"], N.columns); T = N - 2 * G      # T: the sleeve turned around, paying the same costs
bk = pd.concat([pd.read_pickle(f"{Sp.HERE}/data/u8_book_{k}.pkl")[1][a:b] for k, a, b in (("old", *B[0]), ("new", B[1][0], B[3][1]))]).reindex(N.index); L = ("2017-20", "2020-23", "2024", "2025-26")
def srs(x): return " ".join(f"{O.sr(x[a:b].dropna()):+5.2f}" for a, b in B)
def book(s, r=None): n = N.notna().sum(1).clip(lower=1); return ((s.clip(lower=0) * N + (-s.clip(upper=0)) * T).sum(1) / n)
def gross(s): return (s * G).sum(1) / N.notna().sum(1).clip(lower=1)
print("Sharpe in " + ", ".join(L) + " | before costs | correlation with the app's book, turnover of the weights is not charged\nheld equally" + " " * 20, srs(book(N.notna().astype(float))), "|", srs(gross(N.notna().astype(float))))
for n in (5, 10, 20, 40, 60, 90, 180, 365):
    z = (G.rolling(n, min_periods=min(n, 60)).mean() / G.rolling(n, min_periods=min(n, 60)).std().clip(lower=1e-6) * n ** .5).shift(2); zn = (N.rolling(n, min_periods=min(n, 60)).mean() / N.rolling(n, min_periods=min(n, 60)).std().clip(lower=1e-6) * n ** .5).shift(2)
    for t, s in (("held while up", (zn > 0).astype(float)), ("and turned around while down", np.sign(z).where(N.notna()).fillna(0)), ("best fifth only", (zn.rank(axis=1, pct=True) > .8).astype(float) * 5)): x = book(s); print(f"  last {n:3d} days, {t:30s}", srs(x), "|", srs(gross(s)), f"| {x.corr(bk):+.2f}")
d = N.index; h = np.load(f"{Sp.HERE}/data/panel.npz", allow_pickle=True)
