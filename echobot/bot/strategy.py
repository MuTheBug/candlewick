"""
echobot 2.0 strategy: an 8-coin, vol-sized trend book on USDT perpetuals.

This one file is the whole strategy. The live bot (signals.py) and the backtest
(research/backtest_bot.py) both call `target_weights`, so the bot trades exactly
what was tested.

Each day, after the 00:00 UTC close:

  1. Universe: perpetuals with at least 60 daily bars and a 30-day median quote
     volume of at least MIN_DOLLAR_VOL (default $20M).
  2. Trend strength per coin: the mean over lookbacks L = 7, 14, 28, 56 days of
     tanh(2.5 * return_L / (daily_vol_30 * sqrt(L))). Long when positive, short
     when negative.
  3. Size: strength x inverse volatility (the mean of 1/vol over 10, 15, 20 and
     30 days), scaled to gross 1, then smoothed with EMAs of 3, 5 and 8 days.
  4. Keep the 8 largest positions by size, rescaled back to gross 1.
  5. Volatility target: scale the book so its own trailing 30-day realized
     volatility would be TARGET_VOL (default 80% a year). The scale is capped at
     6x and total gross at 3x equity.

Research: research/STRATEGY.md. Parameters were chosen on 2020-04..2024-12 only;
2025-2026 was held out and checked once.
"""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np
import pandas as pd


@dataclass(frozen=True)
class Params:
    lookbacks: tuple = (7, 14, 28, 56)     # trend horizons, days
    k: float = 2.5                         # tanh steepness of the strength signal
    strength_vol: int = 30                 # vol window that normalizes each return
    inv_vol_windows: tuple = (10, 15, 20, 30)
    spans: tuple = (3, 5, 8)               # EMA smoothing of the weights, days
    top_n: int = 8                         # positions kept
    target_vol: float = 0.80               # annualized vol target of the book
    vol_lookback: int = 30                 # realized-vol window for the target
    max_scale: float = 6.0                 # cap on the vol-target multiplier
    max_gross: float = 3.0                 # cap on sum(|w|), in x equity
    cost_bps: float = 7.0                  # cost per side used in the book's own P&L
    min_history: int = 60                  # days of history before a coin trades
    min_dollar_vol: float = 20_000_000.0   # 30-day median quote volume floor
    liq_lookback: int = 30


def eligibility(close: pd.DataFrame, qvol: pd.DataFrame, p: Params) -> pd.DataFrame:
    """True where a coin may be held from the close of that day."""
    has = close.notna()
    hist = has.rolling(p.min_history, min_periods=p.min_history).sum() >= p.min_history
    liq = qvol.reindex_like(close).rolling(p.liq_lookback, min_periods=p.liq_lookback // 2).median()
    return has & hist & (liq >= p.min_dollar_vol)


def _vol_or_nan(sd: pd.DataFrame) -> pd.DataFrame:
    """A volatility that is (almost) zero means the price stopped moving: halted or being
    delisted. pandas' rolling std leaves a ~1e-9 residue there instead of 0, which made
    1/vol huge and put most of the book on a dead coin."""
    return sd.where(sd > 1e-6)


def _normalize(w: pd.DataFrame) -> pd.DataFrame:
    s = w.abs().sum(axis=1).replace(0.0, np.nan)
    return w.div(s, axis=0).fillna(0.0)


def _concentrate(w: pd.DataFrame, n: int) -> pd.DataFrame:
    if not n:
        return w
    rank = w.abs().rank(axis=1, ascending=False, method="first")
    kept = w.where(rank <= n, 0.0)
    return kept.mul(w.abs().sum(axis=1) / kept.abs().sum(axis=1).replace(0.0, np.nan), axis=0).fillna(0.0)


def book_returns(w: pd.DataFrame, ret: pd.DataFrame, cost_bps: float,
                 funding: pd.DataFrame | None = None) -> pd.Series:
    """Daily net return of holding w (decided at close t, held over t+1), with
    drift-aware turnover cost and, if given, funding (longs pay positive rates)."""
    R = ret.reindex_like(w).fillna(0.0).to_numpy()
    W = w.fillna(0.0).to_numpy()
    Wp = np.vstack([np.zeros((1, W.shape[1])), W[:-1]])
    gross = (Wp * R).sum(axis=1)
    drift = Wp * (1.0 + R) / (1.0 + gross)[:, None]
    turn = np.abs(W - drift).sum(axis=1)
    cost = np.concatenate([[0.0], turn[:-1]]) * cost_bps / 1e4
    fund = 0.0
    if funding is not None:
        fund = (Wp * funding.reindex_like(w).fillna(0.0).to_numpy()).sum(axis=1)
    return pd.Series(gross - cost - fund, index=w.index)


def raw_book(close: pd.DataFrame, qvol: pd.DataFrame, p: Params = Params()):
    """Unlevered book (gross 1 on days with positions). Returns (weights, eligibility, returns)."""
    close = close.astype("float64")
    ret = close.pct_change(fill_method=None)
    elig = eligibility(close, qvol, p)
    vol = ret.rolling(p.strength_vol, min_periods=p.strength_vol // 2).std()
    sig = sum(np.tanh(p.k * close.pct_change(L, fill_method=None) / (vol * np.sqrt(L)))
              for L in p.lookbacks) / len(p.lookbacks)
    inv = sum(1.0 / _vol_or_nan(ret.rolling(L, min_periods=L // 2).std())
              for L in p.inv_vol_windows) / len(p.inv_vol_windows)
    w = _normalize((sig * inv).where(elig, 0.0))
    w = sum(w.ewm(span=s).mean() for s in p.spans) / len(p.spans)
    return _concentrate(w, p.top_n).fillna(0.0), elig, ret


def target_weights(close: pd.DataFrame, qvol: pd.DataFrame, p: Params = Params(),
                   funding: pd.DataFrame | None = None, exclude=()):
    """Final target weights (signed fraction of equity), one row per day.
    `exclude`: coins never to hold (e.g. too coarse a lot size for the account); they
    are treated as ineligible on every day, so the book picks the next-best coins.
    Returns (weights, eligibility, scale) where scale is the vol-target multiplier."""
    drop = [c for c in exclude if c in close.columns]
    if drop:
        W, elig, scale = target_weights(close.drop(columns=drop), qvol.drop(columns=drop, errors="ignore"),
                                        p, None if funding is None else funding.drop(columns=drop, errors="ignore"))
        return (W.reindex(columns=close.columns, fill_value=0.0),
                elig.reindex(columns=close.columns, fill_value=False), scale)
    w, elig, ret = raw_book(close, qvol, p)
    net = book_returns(w, ret, p.cost_bps, funding)
    rv = net.rolling(p.vol_lookback, min_periods=p.vol_lookback // 2).std() * np.sqrt(365.0)
    scale = (p.target_vol / rv).shift(1).clip(upper=p.max_scale).fillna(0.0)
    W = w.mul(scale, axis=0)
    g = W.abs().sum(axis=1)
    W = W.mul((p.max_gross / g.replace(0.0, np.nan)).clip(upper=1.0).fillna(1.0), axis=0)
    return W, elig, scale
