# Intraday test: same trend signal built on 4h bars, rebalanced every 1/2/3/6 bars.
import sys, os, warnings, numpy as np, pandas as pd
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); import rh
P = sys.argv[2]
d = rh.load(); cols = list(d["c"].columns)
t = np.load(f"{P}/t.npy"); syms = open(f"{P}/symbols.txt").read().split()
base = [s[:-4] if s.endswith("USDT") else s for s in syms]
a = np.load(f"{P}/c.npy", mmap_mode="r")
n4 = len(t) // 4; t4 = t[:n4 * 4:4]; assert t[0] % 14400 == 0
x = np.asarray(a[:n4 * 4], dtype=np.float32).reshape(n4, 4, -1)
last = np.full(x.shape[::2], np.nan, np.float32)
for k in range(4):
    v = x[:, k, :]; last = np.where(np.isfinite(v), v, last)
c4 = pd.DataFrame(last, index=pd.to_datetime(t4, unit="s", utc=True), columns=base)
c4 = c4.loc[:, ~c4.columns.duplicated()].reindex(columns=cols)
idx4 = c4.index
el4 = d["elig"].shift(1).reindex(idx4, method="ffill").fillna(False).astype(bool)
F4 = (d["F"].reindex(idx4, method="ffill") / 6.0).fillna(0.0)
r4 = c4.pct_change(fill_method=None).where(el4.shift(1, fill_value=False) | el4).fillna(0.0).clip(-0.9, 5)
B = 6  # bars per day
vol = r4.rolling(30 * B, min_periods=15 * B).std() * np.sqrt(B)   # daily-scaled vol
def book(lbs_days, top, spans_days=(3, 5, 8), k=2.5, ivl=15):
    sig = sum(np.tanh(k * c4.pct_change(int(L * B), fill_method=None) / (vol * np.sqrt(L))) for L in lbs_days) / len(lbs_days)
    iv = 1.0 / (r4.rolling(ivl * B, min_periods=ivl * B // 2).std() * np.sqrt(B)).replace(0, np.nan)
    w = rh.normalize((sig * iv).where(el4, 0.0))
    w = sum(w.ewm(span=s * B).mean() for s in spans_days) / len(spans_days) if spans_days else w
    return rh.concentrate(w, top).fillna(0.0)
def sim(W, cost=7.0):
    R = r4.to_numpy(); Wn = W.to_numpy()
    Wp = np.vstack([np.zeros((1, Wn.shape[1])), Wn[:-1]])
    g = (Wp * R).sum(1); drift = Wp * (1 + R) / (1 + g)[:, None]
    turn = np.abs(Wn - drift).sum(1)
    net = g - np.concatenate([[0], turn[:-1]]) * cost / 1e4 - (Wp * F4.to_numpy()).sum(1)
    return pd.Series(net, index=idx4), turn
def lev(W, tv=0.80, lb=30, cap=3.0):
    n, _ = sim(W); rv = n.rolling(lb * B, min_periods=lb * B // 2).std() * np.sqrt(365 * B)
    W = W.mul((tv / rv).shift(1).clip(upper=6.0).fillna(0.0), axis=0)
    g = W.abs().sum(1); return W.mul((cap / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
def hold(W, every):
    if every == 1: return W
    m = pd.Series((np.arange(len(W)) % every) == 0, index=W.index)
    return W.where(m, np.nan).ffill().fillna(0.0)
def sh(net, lo, hi):
    x = net[(net.index >= pd.Timestamp(lo, tz="UTC")) & (net.index <= pd.Timestamp(hi, tz="UTC"))]
    x = x.groupby(x.index.floor("D")).apply(lambda s: (1 + s).prod() - 1)
    return x.mean() / x.std() * np.sqrt(365)
cD, retD, eligD = d["c"], d["ret"], d["elig"]
v30 = retD.rolling(30, min_periods=15).std()
def bookD(lbs, top, spans=(3, 5, 8), k=2.5, ivl=15):
    sig = sum(np.tanh(k * cD.pct_change(L) / (v30 * np.sqrt(L))) for L in lbs) / len(lbs)
    w = rh.normalize((sig * rh.inv_vol(retD, ivl)).where(eligD, 0.0))
    return rh.concentrate(rh.ema_ens(w, spans), top)
def levD(W):
    W = rh.vol_target(W, d, 0.40) * 2.0
    g = W.abs().sum(1); return W.mul((3.0 / g.replace(0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
WD = levD(bookD((7, 14, 28, 56), 8)).fillna(0.0)
nD, _ = rh.simulate(WD, d)
x = nD[(nD.index >= pd.Timestamp("2022-01-01", tz="UTC")) & (nD.index <= rh.IS_END)]
print("daily sim 22-24", x.mean() / x.std() * np.sqrt(365))
W4 = WD.copy(); W4.index = WD.index + pd.Timedelta(hours=20)
W4 = W4.reindex(idx4).ffill().fillna(0.0)
n4, _ = sim(W4)
print("same daily weights in 4h sim 22-24", sh(n4, '2022-01-01', '2024-12-31'))
r4d = (1 + r4).groupby(r4.index.floor("D")).prod() - 1
xr = retD.reindex(columns=cols)
m = (xr.index >= pd.Timestamp("2022-01-01", tz="UTC")) & (xr.index <= rh.IS_END)
diff = (r4d.reindex(xr.index)[m] - xr[m]).abs().where(eligD[m])
print("max abs diff daily ret (eligible):", np.nanmax(diff.values), "mean", np.nanmean(diff.values))
print(diff.stack().sort_values().tail(8))
