"""Daily portfolio backtester: target weights in, net returns out.

W[d] is decided from data up to 00:00 UTC ending row d, filled at exec[d] (one hour later), held to exec[d+1].
Costs: taker fee on every traded dollar + liquidity-scaled slippage; funding paid/received at actual stamps.
"""
import os
import numpy as np, pandas as pd

D = os.environ.get("DATA") or os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")   # DATA: another data folder
FEE = 5e-4
SPLITS = {"train": ("2020-07-01", "2024-01-01"), "valid": ("2024-01-01", "2025-01-01"), "holdout": ("2025-01-01", "2026-11-30")}
# Perps on stocks, ETFs, metals, fiat, stablecoins and indices. Identified by near-dead weekends (median weekend/weekday
# volatility < 0.6 or volume < 0.4) plus a hand list: contract identity, not performance.
NOT_CRYPTO = set(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "not_crypto.txt")).read().split())

def load(path=False, end=None):
    """end: physically drop every row from this date on (and symbols not yet listed), so tuning cannot see it"""
    z = np.load(f"{D}/panel.npz", allow_pickle=True)
    P = {k: z[k] for k in z.files if path or k != "path"}
    P["dates"] = pd.DatetimeIndex(P["dates"])
    if end:
        n = int((P["dates"] < end).sum()); keep = np.isfinite(P["close"][:n]).any(0)
        P = {k: v[:n] if k == "dates" else v[keep] if k == "syms" else v[:n][:, keep] for k, v in P.items()}
    ex, last = P["exec"], P["last"]
    nxt = np.full_like(ex, np.nan); nxt[:-1] = ex[1:]
    # contract stopped trading before next exec: settle at the last print of the following day (or of today)
    ln = np.full_like(ex, np.nan); ln[:-1] = last[1:]
    r = np.where(np.isfinite(nxt), nxt, np.where(np.isfinite(ln), ln, ex)) / ex - 1
    P["r"] = np.where(np.isfinite(ex), r, 0.0)
    P["tradable"] = np.isfinite(ex)
    adv = pd.DataFrame(np.where(P["qv"] > 0, P["qv"], np.nan)).rolling(30, min_periods=5).median().values
    P["adv"] = np.nan_to_num(adv)
    P["age"] = np.cumsum(np.isfinite(P["close"]), 0)
    with np.errstate(divide="ignore"):
        P["slip"] = np.clip(3e-4 * np.sqrt(1e8 / np.maximum(P["adv"], 1e4)), 1e-4, 50e-4)
    P["crypto"] = np.array([s not in NOT_CRYPTO for s in P["syms"]])
    return P

def simulate(P, W, cost_mult=1.0, band=0.0):
    """W: (T,N) target weights as a fraction of equity. Returns dict of daily series."""
    W = np.where(P["tradable"], np.nan_to_num(W), 0.0)
    r, fund = P["r"], P["fund"]
    c = (FEE + P["slip"]) * cost_mult
    if band:
        return _loop(W, r, fund, c, band)
    gross = (W * r).sum(1); fpay = (W * fund).sum(1)
    pr = gross - fpay
    drift = np.zeros_like(W)
    drift[1:] = W[:-1] * (1 + r[:-1]) / np.maximum(1 + pr[:-1], 0.05)[:, None]
    tr = np.abs(W - drift); cost = (tr * c).sum(1)
    return dict(net=pr - cost, price=gross, fund=-fpay, cost=cost, turn=tr.sum(1), gross=np.abs(W).sum(1), nete=W.sum(1), W=W)

def _loop(W, r, fund, c, band):
    T, N = W.shape; cur = np.zeros(N); H = np.zeros_like(W)
    out = {k: np.zeros(T) for k in ("net", "price", "fund", "cost", "turn")}
    for t in range(T):
        tgt = W[t]; go = (np.abs(tgt - cur) > band * np.maximum(np.abs(tgt), 1e-9)) | (tgt == 0) | (np.sign(tgt) != np.sign(cur))
        new = np.where(go, tgt, cur); d = np.abs(new - cur)
        g, f, k = new @ r[t], new @ fund[t], d @ c[t]
        out["price"][t], out["fund"][t], out["cost"][t], out["turn"][t], out["net"][t] = g, -f, k, d.sum(), g - f - k
        H[t] = new; cur = new * (1 + r[t]) / max(1 + g - f - k, 0.05)
    out.update(gross=np.abs(H).sum(1), nete=H.sum(1), W=H); return out

def mask(P, split):
    a, b = SPLITS[split]; d = P["dates"]; return (d >= a) & (d < b)

def stats(x, ann=365):
    x = np.asarray(x); eq = np.cumprod(1 + x); n = len(x)
    if n < 20 or x.std() == 0: return dict(sharpe=0, cagr=0, vol=0, mdd=0, calmar=0)
    dd = (eq / np.maximum.accumulate(np.r_[1, eq])[1:] - 1).min(); cagr = eq[-1] ** (ann / n) - 1 if eq[-1] > 0 else -1
    return dict(sharpe=x.mean() / x.std() * ann ** .5, cagr=cagr, vol=x.std() * ann ** .5, mdd=dd, calmar=cagr / -dd if dd < 0 else 0)
