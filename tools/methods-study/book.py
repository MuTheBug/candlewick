# Echo's daily book in compiled code (same steps as echobot/bot/strategy.py), so hundreds of score
# variants can be tried. Book(...).run(score) returns the daily net returns of an account that holds
# the 8 strongest coins by |score| x inverse volatility, smoothed, at an 80% volatility target.
import os
import numpy as np
import numba as nb
import pandas as pd

EXCLUDE = {"NVDA", "TSLA", "MSTR", "SPY", "QQQ", "INTC", "MU", "MRVL", "AMD", "SNDK", "SKHYNIX", "NOK", "EWY",
           "SOXL", "CRCL", "SPCX", "XAG", "XAU", "XAUT", "PAXG", "CL", "BZ", "SLX", "BILL", "COIN", "GENIUS",
           "CHIP", "BTW", "ZEST"}


@nb.njit(cache=True)
def _simulate(W, R, F, cps):
    T, N = W.shape; net = np.zeros(T); tn = np.zeros(T); cost = 0.0
    for t in range(T):
        g = f = u = 0.0
        if t > 0:
            for j in range(N):
                w = W[t - 1, j]
                if w != 0.0: g += w * R[t, j]; f += w * F[t, j]
        for j in range(N):
            w = W[t - 1, j] if t > 0 else 0.0
            u += abs(W[t, j] - w * (1 + R[t, j]) / (1 + g))
        net[t] = g - cost - f; cost = u * cps; tn[t] = u
    return net, tn


@nb.njit(cache=True)
def _weights(X, spans, top):
    """Gross 1, the average of three EMAs (pandas' adjusted form), the `top` largest, rescaled."""
    T, N = X.shape; O = np.zeros((T, N)); a = 1 - 2.0 / (spans + 1); num = np.zeros((len(spans), N)); den = np.zeros(len(spans))
    w = np.zeros(N)
    for t in range(T):
        g = 0.0
        for j in range(N): g += abs(X[t, j])
        w[:] = 0.0
        for k in range(len(spans)):
            den[k] = den[k] * a[k] + 1.0
            for j in range(N):
                num[k, j] = num[k, j] * a[k] + (X[t, j] / g if g > 0 else 0.0)
                w[j] += num[k, j] / den[k] / len(spans)
        tot = np.abs(w).sum()
        if tot <= 0: continue
        if top > 0:
            idx = np.argsort(-np.abs(w), kind='mergesort')[:top]; kept = 0.0
            for j in idx: kept += abs(w[j])
            for j in idx: O[t, j] = w[j] * tot / kept if kept > 0 else 0.0
        else:
            O[t] = w
    return O


@nb.njit(cache=True)
def _target(W, net, tv, lb, cap, gross):
    """Scale to `tv` a year on the book's own last `lb` days, one day late; cap the scale and the gross."""
    T = len(net); S = np.zeros_like(W); prev = 0.0
    for t in range(T):
        a = max(0, t - lb + 1); n = t + 1 - a
        rv = net[a:t + 1].std() * np.sqrt(n / (n - 1.0)) * np.sqrt(365.0) if n >= lb // 2 else 0.0
        sc = prev; prev = min(cap, tv / rv) if rv > 0 else (cap if n >= lb // 2 else 0.0)
        g = np.abs(W[t]).sum() * sc
        if g > gross: sc *= gross / g
        S[t] = W[t] * sc
    return S


class Book:
    def __init__(self, data, min_dvol=20e6, min_hist=60):
        rd = lambda k: pd.read_pickle(os.path.join(data, k + '.pkl'))
        c = rd('c').astype('float64'); keep = [s for s in c.columns if s not in EXCLUDE]; c = c[keep]
        qv, F = rd('qv')[keep], rd('funding')[keep]
        self.cols, self.index = keep, c.index
        ret = c.pct_change(fill_method=None); has = c.notna()
        el = has & (has.rolling(min_hist, min_periods=min_hist).sum() >= min_hist) & (qv.rolling(30, min_periods=15).median() >= min_dvol)
        sd = lambda L: (lambda s: s.where(s > 1e-6))(ret.rolling(L, min_periods=L // 2).std())
        v = ret.rolling(30, min_periods=15).std()
        St = sum(np.tanh(2.5 * c.pct_change(L, fill_method=None) / (v * np.sqrt(L))) for L in (7, 14, 28, 56)) / 4
        self.iv = (sum(1.0 / sd(L) for L in (10, 15, 20, 30)) / 4).fillna(0.0).to_numpy()
        self.trend = St.fillna(0.0).to_numpy(); self.elig = el.to_numpy(); self.vol = v.to_numpy()
        self.iv = np.where(np.isfinite(self.iv) & St.notna().to_numpy(), self.iv, 0.0)
        self.R = ret.fillna(0.0).to_numpy(); self.F = F.fillna(0.0).to_numpy(); self.has = has.to_numpy()
        self.close = c

    def run(self, score, top=8, spans=(3.0, 5.0, 8.0), tv=0.8, cap=6.0, gross=3.0, cost=7.0, weights=False):
        X = np.where(self.elig, np.nan_to_num(score) * self.iv, 0.0)
        W = _weights(X, np.array(spans, dtype=np.float64), top)
        net, _ = _simulate(W, self.R, self.F, cost / 1e4)
        T = _target(W, net, tv, 30, cap, gross)
        T = np.where(self.has, T, 0.0)
        net, tn = _simulate(T, self.R, self.F, cost / 1e4)
        return (net, tn, T) if weights else net

    def days(self, a, b):
        i = self.index; return np.asarray((i >= pd.Timestamp(a, tz='UTC')) & (i <= pd.Timestamp(b, tz='UTC')))


def stats(x):
    eq = np.cumprod(1 + x); s = x.std(ddof=1)
    return (eq[-1] ** (365 / len(x)) - 1 if eq[-1] > 0 else -1.0, x.mean() / s * 365 ** .5 if s > 0 else 0.0,
            (eq / np.maximum(np.maximum.accumulate(eq), 1.0) - 1).min())
