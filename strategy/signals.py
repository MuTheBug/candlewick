"""Signal library. Every function uses rows <= d only. Sleeves return unit-ish weights; see `vol_target`."""
import numpy as np, pandas as pd
import warnings; warnings.filterwarnings("ignore")

def prep(P):
    c = pd.DataFrame(P["close"]); P["lc"] = np.log(c)
    P["ret"] = P["lc"].diff()
    P["vol"] = np.sqrt((pd.DataFrame(P["rv"]).where(c.notna()) ** 2).ewm(halflife=20, min_periods=7).mean()).clip(lower=0.01)
    P["fs"] = pd.DataFrame(P["fsig"]).where(c.notna())
    btc = list(P["syms"]).index("BTCUSDT"); P["btc"] = btc; P["eth"] = list(P["syms"]).index("ETHUSDT")
    m = P["ret"][btc]
    P["beta"] = (P["ret"].ewm(halflife=30, min_periods=15).cov(m).div(m.ewm(halflife=30, min_periods=15).var(), axis=0)).clip(0.2, 2.5).fillna(1.0)
    return P

def universe(P, n=50, min_age=30, min_adv=1e7):
    ok = P["tradable"] & P["crypto"][None] & (P["age"] >= min_age) & (P["adv"] >= min_adv) & np.isfinite(P["close"])
    a = np.where(ok, P["adv"], -1.0); k = np.argsort(-a, 1); rk = np.empty_like(k)
    np.put_along_axis(rk, k, np.arange(a.shape[1])[None].repeat(len(a), 0), 1)
    return ok & (rk < n)

def zrank(x, U):
    """cross-sectional rank in [-1,1], NaN outside the universe"""
    x = pd.DataFrame(np.asarray(x)).where(U); n = x.notna().sum(axis=1)
    return ((x.rank(axis=1) - 0.5).div(n, axis=0) * 2 - 1).where(n >= 8, np.nan)

# ---- time-series trend
def trend(P, U, lbs=(10, 20, 40, 80), short=1.0, smooth=1, cap=1.0):
    s = sum(np.tanh(P["lc"].diff(L) / (P["vol"] * np.sqrt(L)) * 1.5).fillna(0) for L in lbs) / len(lbs)
    if smooth > 1: s = s.ewm(span=smooth).mean()
    s = s.where(s > 0, s * short).clip(-cap, cap)
    return (s / P["vol"]).where(U, 0).fillna(0).values / np.maximum(U.sum(1), 5)[:, None]

def breakout(P, U, n_in=40, n_out=20, short=1.0):
    c = P["lc"]; hi, lo = c.rolling(n_in, min_periods=n_in).max(), c.rolling(n_in, min_periods=n_in).min()
    xl, xh = c.rolling(n_out).min(), c.rolling(n_out).max()
    s = pd.DataFrame(np.nan, c.index, c.columns)
    s = s.mask((c <= xl) | (c >= xh), 0.0).mask(c >= hi, 1.0).mask(c <= lo, -1.0).ffill().fillna(0)
    s = s.where(s > 0, s * short)
    return (s / P["vol"]).where(U, 0).fillna(0).values / np.maximum(U.sum(1), 5)[:, None]

# ---- cross-sectional scores (higher = want long)
def f_mom(P, L=30, skip=0):  return (P["lc"].shift(skip) - P["lc"].shift(L)) / (P["vol"] * np.sqrt(L))
def f_carry(P, k=7):         return -P["fs"].rolling(k, min_periods=max(1, k // 2)).mean()
def f_rev(P, k=2):           return -(P["lc"].diff(k)) / P["vol"]
def f_lowvol(P, k=20):       return -pd.DataFrame(P["rv"]).where(P["lc"].notna()).rolling(k, min_periods=k // 2).mean()
def f_max(P, k=20):          return -P["ret"].rolling(k, min_periods=k // 2).max()
def f_age(P, cap=400):       return pd.DataFrame(np.minimum(P["age"], cap).astype(float))
def f_volsurge(P, a=5, b=60):
    q = np.log(pd.DataFrame(P["qv"]).where(P["qv"] > 0)); return -(q.rolling(a, min_periods=2).mean() - q.rolling(b, min_periods=15).mean())
def f_taker(P, k=5):
    q = pd.DataFrame(P["qv"]); return (pd.DataFrame(P["tbqv"]).rolling(k).sum() / q.rolling(k).sum().where(lambda x: x > 0))
def f_hi(P, k=60):           return P["lc"] - P["lc"].rolling(k, min_periods=k // 2).max()
def f_size(P):               return pd.DataFrame(np.log(np.maximum(P["adv"], 1)))
FACTORS = dict(mom=f_mom, carry=f_carry, rev=f_rev, lowvol=f_lowvol, max=f_max, age=f_age, volsurge=f_volsurge, taker=f_taker, hi=f_hi, size=f_size)

def xs(P, U, score, q=0.4, smooth=1, neutral="beta", hedge=False):
    """long/short on a cross-sectional score: tails beyond q, inverse-vol weights, each side gross 0.5, beta-balanced."""
    z = score if isinstance(score, pd.DataFrame) else pd.DataFrame(score)
    z = zrank(z, U)
    if smooth > 1: z = zrank(z.ewm(span=smooth, min_periods=1).mean(), U)
    w = (np.sign(z) * (z.abs() - q).clip(lower=0) / P["vol"]).fillna(0).values
    L, S = np.maximum(w, 0), np.maximum(-w, 0); b = P["beta"].values if neutral == "beta" else 1.0
    sl, ss = (L * b).sum(1, keepdims=True), (S * b).sum(1, keepdims=True); ok = (sl > 0) & (ss > 0)
    return np.where(ok, 0.5 * L / np.where(sl > 0, sl, 1) - 0.5 * S / np.where(ss > 0, ss, 1), 0)

# ---- sizing
def vol_target(P, W, sim_net, target=0.2, hl=30, max_gross=3.0, max_w=0.25, max_short=None):
    """scale by trailing realised vol of the sleeve's own (lagged) returns; sim_net[d] is realised after d+1, so lag 2"""
    v = pd.Series(sim_net).where(np.abs(W).sum(1) > 0).ewm(halflife=hl, min_periods=20).std().shift(2) * 365 ** .5
    k = (target / v).fillna(0).clip(upper=1e3).values[:, None]; X = W * k
    lo = np.full(X.shape[1], -(max_short or max_w)); lo[[P["btc"], P["eth"]]] = -max_w   # alt shorts can squeeze +400% in a day
    X = np.clip(X, lo, max_w); g = np.abs(X).sum(1, keepdims=True)
    return X * np.minimum(1, max_gross / np.maximum(g, 1e-9))

# ---- second batch
def _resid(P):
    if "resid" not in P: P["resid"] = P["ret"] - P["beta"].shift(1).mul(P["ret"][P["btc"]], axis=0)
    return P["resid"]
def f_resmom(P, L=30):       r = _resid(P); return r.rolling(L, min_periods=L // 2).sum() / (r.rolling(L, min_periods=L // 2).std() * np.sqrt(L))
def f_dcarry(P, a=3, b=30):  f = P["fs"]; return -(f.rolling(a, min_periods=1).mean() - f.rolling(b, min_periods=10).mean())
def f_takerres(P, k=5, b=60):
    x = f_taker(P, 1); return x.rolling(k, min_periods=k // 2 + 1).mean() - x.rolling(b, min_periods=20).mean()
def f_pvcorr(P, k=20):
    v = np.log(pd.DataFrame(P["qv"]).where(P["qv"] > 0)).diff(); return -P["ret"].rolling(k, min_periods=k // 2).corr(v)
def f_skew(P, k=30):         return -P["ret"].rolling(k, min_periods=k // 2).skew()
def f_clv(P, k=10):
    h, l, c = (pd.DataFrame(P[x]) for x in ("high", "low", "close")); return ((2 * c - h - l) / (h - l).where(h > l)).rolling(k, min_periods=k // 2).mean()
def f_smooth(P, L=30):       return P["lc"].diff(L) / P["ret"].abs().rolling(L, min_periods=L // 2).sum()
def f_late(P, k=5):          return pd.DataFrame(P["ret_last4h"]).where(P["lc"].notna()).rolling(k, min_periods=1).mean()
def f_illiq(P, k=20):        return np.log((P["ret"].abs() / pd.DataFrame(P["qv"]).where(P["qv"] > 0)).rolling(k, min_periods=k // 2).mean())
def f_beta(P):               return -P["beta"].where(P["lc"].notna())
def f_season(P, w=8):        return sum(P["ret"].shift(7 * i - 1) for i in range(1, w + 1)) / w
FACTORS.update(resmom=f_resmom, dcarry=f_dcarry, takerres=f_takerres, pvcorr=f_pvcorr, skew=f_skew, clv=f_clv, smooth=f_smooth, late=f_late, illiq=f_illiq, beta=f_beta, season=f_season)
