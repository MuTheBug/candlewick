# Research harness for the echobot rebuild. Selection uses ONLY 2020-04..2024-12 (IS) and its
# 2022-2024 sub-period; 2025-2026 (OOS) is printed only when show_oos=True (final candidates).
import os, numpy as np, pandas as pd

# daily c/qv/funding/h/l/o pickles (tools/echobot-backtest/daily.py) and positioning npz files
D = os.environ.get("ECHOBOT_DATA", os.path.join(os.path.dirname(__file__), "..", "data"))
LSD = os.environ.get("ECHOBOT_LS", os.path.join(os.path.dirname(__file__), "..", "ls"))
EXCLUDE = {"NVDA", "TSLA", "MSTR", "SPY", "QQQ", "INTC", "MU", "MRVL", "AMD", "SNDK", "SKHYNIX", "NOK", "EWY",
           "SOXL", "CRCL", "SPCX", "XAG", "XAU", "XAUT", "PAXG", "CL", "BZ", "SLX", "BILL", "COIN", "GENIUS",
           "CHIP", "BTW", "ZEST"}
IS_END = pd.Timestamp("2024-12-31", tz="UTC")
_cache = {}

def load(min_dvol=5e6, min_hist=60):
    k = (min_dvol, min_hist)
    if k in _cache: return _cache[k]
    c = pd.read_pickle(f"{D}/c.pkl"); qv = pd.read_pickle(f"{D}/qv.pkl"); F = pd.read_pickle(f"{D}/funding.pkl")
    h = pd.read_pickle(f"{D}/h.pkl"); l = pd.read_pickle(f"{D}/l.pkl"); o = pd.read_pickle(f"{D}/o.pkl")
    keep = [s for s in c.columns if s not in EXCLUDE]
    c, qv, F, h, l, o = c[keep], qv[keep], F[keep], h[keep], l[keep], o[keep]
    ret = c.pct_change()
    has = c.notna()
    hist = has.rolling(min_hist, min_periods=min_hist).sum() >= min_hist
    liq = qv.rolling(30, min_periods=15).median()
    elig = has & hist & (liq >= min_dvol)
    out = dict(c=c, qv=qv, F=F, h=h, l=l, o=o, ret=ret, elig=elig, liq=liq)
    _cache[k] = out
    return out

def load_ls(cols, index):
    cs = {}
    for s in cols:
        f = os.path.join(LSD, s + ".npz")
        if os.path.exists(f):
            z = np.load(f); cs[s] = pd.Series(z["first"].astype(float), index=pd.to_datetime(z["d"].astype(str), utc=True))
    return pd.DataFrame(cs).reindex(index).reindex(columns=cols)

def simulate(W, d, cost_bps=7.0, funding=True):
    """Daily rebalance to W (decided at close t, held over t+1). Drift-aware turnover cost, real funding."""
    R = d["ret"].reindex_like(W).fillna(0.0).to_numpy()
    Wn = W.fillna(0.0).to_numpy()
    Wp = np.vstack([np.zeros((1, Wn.shape[1])), Wn[:-1]])
    gross = (Wp * R).sum(1)
    drift = Wp * (1 + R) / (1 + gross)[:, None]
    turn = np.abs(Wn - drift).sum(1)
    cost = np.concatenate([[0.0], turn[:-1]]) * cost_bps / 1e4
    fu = (Wp * d["F"].reindex_like(W).fillna(0.0).to_numpy()).sum(1) if funding else 0.0
    net = gross - cost - fu
    return pd.Series(net, index=W.index), pd.Series(turn, index=W.index)

def vol_target(W, d, target=0.40, lb=30, cap=3.0, cost_bps=7.0):
    net, _ = simulate(W, d, cost_bps)
    rv = net.rolling(lb, min_periods=lb // 2).std() * np.sqrt(365)
    sc = (target / rv).shift(1).clip(upper=cap).fillna(0.0)
    return W.mul(sc, axis=0)

def stats(net):
    net = net.dropna()
    if len(net) < 30 or net.std() == 0: return dict(cagr=np.nan, sh=np.nan, mdd=np.nan)
    eq = (1 + net).cumprod(); yrs = len(net) / 365
    cagr = eq.iloc[-1] ** (1 / yrs) - 1 if eq.iloc[-1] > 0 else -1.0
    return dict(cagr=cagr, sh=net.mean() / net.std() * np.sqrt(365), mdd=(eq / eq.cummax() - 1).min())

def report(net, label, start="2020-04-03", show_oos=False, years=False):
    net = net[net.index >= pd.Timestamp(start, tz="UTC")]
    t22 = pd.Timestamp("2022-01-01", tz="UTC")
    parts = [("IS", net[net.index <= IS_END]), ("22-24", net[(net.index >= t22) & (net.index <= IS_END)])]
    if show_oos: parts += [("OOS", net[net.index > IS_END]), ("22-26", net[net.index >= t22])]
    s = f"{label:<44}"
    for nm, x in parts:
        st = stats(x); s += f" | {nm} {st['cagr']*100:6.0f}% {st['sh']:5.2f} {st['mdd']*100:4.0f}%"
    if years:
        eq = (1 + net).cumprod(); y = eq.resample("YE").last(); yr = y.pct_change(); yr.iloc[0] = y.iloc[0] - 1
        yr = yr[yr.index <= (pd.Timestamp("2026-12-31", tz="UTC") if show_oos else IS_END)]
        s += "\n" + " " * 44 + "  " + " ".join(f"{t.year}:{v*100:+.0f}%" for t, v in yr.items())
    print(s, flush=True)
    return net

def normalize(w, gross=1.0):
    s = w.abs().sum(1).replace(0, np.nan)
    return w.div(s, axis=0).mul(gross).fillna(0.0)

def inv_vol(ret, lb):
    return 1.0 / ret.rolling(lb, min_periods=lb // 2).std().replace(0, np.nan)

def concentrate(w, k):
    if not k: return w
    r = w.abs().rank(axis=1, ascending=False, method="first")
    kept = w.where(r <= k, 0.0)
    return kept.mul(w.abs().sum(1) / kept.abs().sum(1).replace(0, np.nan), axis=0).fillna(0.0)

def ema_ens(w, spans):
    if not spans: return w
    return sum(w.ewm(span=s).mean() for s in spans) / len(spans)
