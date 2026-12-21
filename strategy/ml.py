"""Second search: signals from 4h candles + funding on an 8h grid, weights learned walk-forward (fit on the past, trade the future).
All rows are "known at grid time t"; fills one hour later; the target is the return from that fill on."""
import os, numpy as np, pandas as pd, warnings
import engine as E, signals as S
warnings.filterwarnings("ignore"); D = E.D; LIQ, FEE = .35, 5.5e-4; T0 = pd.Timestamp("2020-01-01")

def load(end, step=8):
    """bars of `step` hours. end: rows from this date on are never read."""
    n = int((pd.Timestamp(end) - T0).total_seconds() // 3600); n -= n % step
    ld = lambda f: np.load(f"{D}/h_{f}.npy", mmap_mode="r")[:n]
    sy = np.load(f"{D}/panel.npz", allow_pickle=True)["syms"]; c = np.array(ld("c")); keep = np.isfinite(c).any(0) & np.array([s not in E.NOT_CRYPTO for s in sy])
    c = c[:, keep]; sy = sy[keep]; T = n // step; R = lambda a, f: f(np.asarray(a[:, keep], np.float32).reshape(T, step, -1), axis=1)
    G = dict(syms=sy, T=T, step=step, k=24 // step, t=T0 + pd.to_timedelta((np.arange(T) + 1) * step, "h"))
    G["h"], G["l"], G["qv"], G["fund"] = R(ld("h"), np.fmax.reduce), R(ld("l"), np.fmin.reduce), R(ld("qv"), np.sum), R(ld("fund"), np.sum)
    cf = pd.DataFrame(c).ffill(limit=6).values; G["c"] = cf[step - 1::step]                       # last trade, at most 6h old
    l4 = np.log(cf[3::4]); d4 = np.diff(l4, axis=0, prepend=np.nan); d4 = d4.reshape(T, step // 4, -1); G["rv2"] = np.where(np.isfinite(d4).any(1), np.nansum(d4 ** 2, 1), np.nan)
    ex = np.full_like(G["c"], np.nan); ex[:-1] = c[step::step]                                     # close of the first hour after t
    lastc = pd.DataFrame(c).ffill(limit=24 * 7).values; nx = np.full_like(ex, np.nan); nx[:-1] = ex[1:]; ln = np.full_like(ex, np.nan); ln[:-1] = lastc[2 * step - 1::step]
    G["ex"] = ex; G["r"] = np.where(np.isfinite(ex), np.where(np.isfinite(nx), nx, np.where(np.isfinite(ln), ln, ex)) / ex - 1, 0.)
    hf = np.array(ld("fund")[:, keep]); f1 = np.zeros_like(ex)                                     # paid while held: stamps in (t+1h, t+step+1h]
    cs = np.vstack([np.zeros((1, hf.shape[1])), np.cumsum(hf.astype(np.float64), 0)]); a = np.minimum((np.arange(T) + 1) * step + 1, n); b = np.minimum(a + step, n); G["pay"] = cs[b] - cs[a]
    k = G["k"]; dq = pd.DataFrame(G["qv"]).rolling(k, min_periods=1).sum(); live = np.isfinite(G["c"])
    G["adv"] = np.nan_to_num(dq.where(live & (dq > 0)).rolling(30 * k, min_periods=5 * k).median().values) * LIQ
    G["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(G["adv"], 1e4)), 1e-4, 50e-4); G["age"] = np.cumsum(live, 0) / k; G["tradable"] = np.isfinite(ex); G["live"] = live
    pr = np.load(f"{D}/prem4.npy", mmap_mode="r")[: n // 4][:, keep].astype(np.float64).reshape(T, step // 4, -1); G["prem"] = np.nanmean(pr, 1)
    G["btc"], G["eth"] = [list(sy).index(s) for s in ("BTCUSDT", "ETHUSDT")]; G["lc"] = pd.DataFrame(np.log(G["c"]))
    return G

def universe(G, n=60, min_age=30, min_adv=1e7):
    ok = G["tradable"] & G["live"] & (G["age"] >= min_age) & (G["adv"] >= min_adv); a = np.where(ok, G["adv"], -1.); rk = (-a).argsort(1).argsort(1); return ok & (rk < n)

def features(G):
    k = G["k"]; lc = G["lc"]; F = {}; live = pd.DataFrame(G["live"]); ro = lambda x, d, f, mp=.5: getattr(x.rolling(int(d * k), min_periods=max(1, int(d * k * mp))), f)()
    rv2 = pd.DataFrame(G["rv2"]).where(live); vol = np.sqrt(rv2.ewm(halflife=20 * k, min_periods=7 * k).mean() * k).clip(lower=.01); G["vol"] = vol       # daily vol
    r = lc.diff(); m = r[G["btc"]]; beta = r.ewm(halflife=30 * k, min_periods=15 * k).cov(m).div(m.ewm(halflife=30 * k, min_periods=15 * k).var(), axis=0).clip(.2, 2.5).fillna(1.); G["beta"] = beta
    res = r - beta.shift(1).mul(m, axis=0); f = pd.DataFrame(G["fund"]).where(live) * 1.
    for d in (1, 3, 7, 14, 30, 60): F[f"mom{d}"] = lc.diff(d * k) / (vol * d ** .5)
    for d in (3, 7, 14, 30, 60): F[f"res{d}"] = ro(res, d, "sum") / (ro(res, d, "std") * (d * k) ** .5)
    for d in (1, 3, 7, 14, 30): F[f"fund{d}"] = f.rolling(d * k, min_periods=1).mean()
    pm = pd.DataFrame(G["prem"]).where(live)
    for d in (1 / 3, 1, 3, 7): F[f"prem{d:.0f}" if d >= 1 else "prem8h"] = pm.rolling(max(1, round(d * k)), min_periods=1).mean()
    F["dprem"] = F["prem1"] - F["prem7"]
    F["dfund"] = F["fund3"] - F["fund30"]
    h, l = pd.DataFrame(G["h"]).where(live), pd.DataFrame(G["l"]).where(live)
    for d in (20, 60, 120): F[f"hi{d}"] = (lc - np.log(ro(h, d, "max"))) / vol; F[f"lo{d}"] = (lc - np.log(ro(l, d, "min"))) / vol
    c = np.exp(lc); hd, ld = h.rolling(k).max(), l.rolling(k).min(); clv = (2 * c - hd - ld) / (hd - ld).where(hd > ld)
    F["clv1"] = clv
    for d in (3, 10, 20): F[f"clv{d}"] = ro(clv, d, "mean")
    for d in (1, 5, 20, 60): F[f"rv{d}"] = np.sqrt(ro(rv2, d, "mean") * k)
    F["rvchg"] = F["rv5"] / F["rv60"]
    q = np.log(pd.DataFrame(G["qv"]).where(live & (G["qv"] > 0))); F["q1"] = ro(q, 1, "mean") - ro(q, 20, "mean"); F["q7"] = ro(q, 7, "mean") - ro(q, 60, "mean")
    F["size"] = pd.DataFrame(np.log(np.maximum(G["adv"], 1.))); F["age"] = pd.DataFrame(np.minimum(G["age"], 720.)); F["beta"] = beta
    F["skew"] = ro(r, 30, "skew"); F["max"] = ro(r, 20, "max") / vol; F["smooth"] = lc.diff(14 * k) / ro(r.abs(), 14, "sum")
    F["illiq"] = np.log(ro(r.abs() / pd.DataFrame(G["qv"]).where(G["qv"] > 0), 20, "mean")); F["wk"] = sum(lc.shift(7 * k * i - k) - lc.shift(7 * k * i) for i in range(1, 5)) / vol
    F["pv"] = r.rolling(20 * k, min_periods=10 * k).corr(q.diff())
    return F

def ranks(F, U):
    """(samples, features) in [-1,1] for the universe rows, plus their (time, coin) index"""
    ti, ci = np.nonzero(U); X = np.zeros((len(ti), len(F)), np.float32)
    for j, x in enumerate(F.values()): X[:, j] = S.zrank(x.values, U).fillna(0).values[ti, ci]
    return X, ti, ci

def target(G, U, days):
    """rank of the vol-scaled return net of beta and funding over the next `days`, from the fill price on"""
    n = int(days * G["k"]); lr = pd.DataFrame(np.log1p(np.maximum(G["r"], -.99)) - G["pay"]); f = lr[::-1].rolling(n, min_periods=n).sum()[::-1]
    f = (f.sub(G["beta"].mul(f[G["btc"]], axis=0))) / G["vol"]; return S.zrank(f.values, U).values

def trend(G, U, lbs=(10, 20, 40, 80), short=.5):
    k = G["k"]; s = sum(np.tanh(G["lc"].diff(L * k) / (G["vol"] * L ** .5) * 1.5).fillna(0) for L in lbs) / len(lbs); s = s.where(s > 0, s * short); return (s / G["vol"]).where(U, 0).fillna(0).values / np.maximum(U.sum(1), 5)[:, None]

def book(G, U, score, q=.2, smooth=1., neutral="beta"):
    """score (T,N) -> long/short weights, each side 0.5; smooth = EMA span in days of the score"""
    z = S.zrank(score, U)
    if smooth: z = S.zrank(z.ewm(span=max(1, smooth * G["k"]), min_periods=1).mean(), U)
    w = (np.sign(z) * (z.abs() - q).clip(lower=0) / G["vol"]).fillna(0).values; Lg, Sh = np.maximum(w, 0), np.maximum(-w, 0); b = G["beta"].values if neutral == "beta" else 1.
    sl, ss = (Lg * b).sum(1, keepdims=True), (Sh * b).sum(1, keepdims=True); ok = (sl > 0) & (ss > 0); return np.where(ok, .5 * Lg / np.where(sl > 0, sl, 1) - .5 * Sh / np.where(ss > 0, ss, 1), 0)

def vt(G, W, target=.2, hl=30, max_gross=3., max_w=.25, max_short=None):
    k = G["k"]; x = (W * G["r"]).sum(1) - (W * G["pay"]).sum(1); v = pd.Series(x).where(np.abs(W).sum(1) > 0).ewm(halflife=hl * k, min_periods=20 * k).std().shift(2) * (365 * k) ** .5
    X = W * (target / v).fillna(0).clip(upper=1e3).values[:, None]; lo = np.full(X.shape[1], -(max_short or max_w)); lo[[G["btc"], G["eth"]]] = -max_w
    X = np.clip(X, lo, max_w); g = np.abs(X).sum(1, keepdims=True); return X * np.minimum(1, max_gross / np.maximum(g, 1e-9))

def sim(G, W, band=.2, mult=1.):
    return E._loop(np.where(G["tradable"], np.nan_to_num(W), 0.), G["r"], G["pay"], (FEE + G["slip"]) * mult, band)
def daily(G, x, a=None, b=None):
    d = (1 + pd.Series(x, G["t"])).resample("D", closed="left").prod() - 1; return d[(d.index >= (a or "1900")) & (d.index < (b or "2100"))].values
def line(G, s, a, b):
    x = daily(G, s["net"], a, b); st = E.stats(x); m = (G["t"] >= a) & (G["t"] < b); return f"SR {st['sharpe']:.2f} CAGR {st['cagr']:.0%} DD {st['mdd']:.0%} worst {x.min():.1%} turn/d {s['turn'][m].mean() * G['k']:.2f} cost/y {s['cost'][m].mean() * G['k'] * 365:.0%} gross {s['gross'][m].mean():.1f}"

def walk(G, U, F, days, fit, every=90, first="2021-01-01"):
    """expanding window; each block predicted by a model that saw only targets finished before the block starts"""
    X, ti, ci = ranks(F, U); y = target(G, U, days)[ti, ci]; out = np.full(U.shape, np.nan); t = pd.DatetimeIndex(G["t"]); gap = int((days + 1) * G["k"]) + 1; s = int(np.searchsorted(t, pd.Timestamp(first)))
    while s < G["T"]:
        e = min(G["T"], s + every * G["k"]); tr = (ti < s - gap) & np.isfinite(y); te = (ti >= s) & (ti < e)
        if te.any(): out[ti[te], ci[te]] = fit(X[tr], y[tr], ti[tr], X[te])
        s = e
    return out
