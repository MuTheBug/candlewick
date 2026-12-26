"""
Live signal for echobot 2.0.

Fetches CLOSED daily klines (close and quote volume) for every USDT perpetual on the
selected venue, then runs strategy.target_weights, the same function the backtest
uses. The in-progress bar is dropped, so there is no look-ahead.

Returns the current target weights: {exchange_symbol: signed fraction of equity}.
"""
from __future__ import annotations

import time

import pandas as pd

import strategy

# non-crypto names (tokenized stocks / metals / FX) excluded from the crypto universe
EXCLUDE = {"NVDA", "TSLA", "MSTR", "SPY", "QQQ", "INTC", "MU", "MRVL", "AMD", "SNDK",
           "SKHYNIX", "NOK", "EWY", "SOXL", "CRCL", "SPCX", "XAG", "XAU", "XAUT", "PAXG",
           "CL", "BZ", "SLX", "BILL", "COIN", "GENIUS", "CHIP", "BTW", "ZEST"}


def params_from(cfg) -> strategy.Params:
    """Strategy parameters, with the user-tunable ones taken from the config."""
    return strategy.Params(top_n=cfg.top_n, target_vol=cfg.target_vol, max_gross=cfg.max_gross,
                           min_history=cfg.min_history_days, min_dollar_vol=cfg.min_dollar_vol)


def fetch_universe_klines(client, cfg, log=print):
    """Return (close_df, quote_volume_df, base_to_symbol) of CLOSED daily bars.

    Kline rows follow Binance's layout: [openTime, o, h, l, close, volume, closeTime,
    quoteVolume, ...]. The Bybit client returns the same layout.
    """
    filt = client.load_filters()                      # symbol -> filters (PERPETUAL USDT)
    base_to_symbol = {}
    for sym, f in filt.items():
        base = f["base"]
        if base in EXCLUDE:
            continue
        base_to_symbol[base] = sym                    # e.g. BTC -> BTCUSDT
    now_ms = int(time.time() * 1000)
    closes, qvols = {}, {}
    syms = sorted(base_to_symbol.items())
    for i, (base, sym) in enumerate(syms):
        try:
            kl = client.klines(sym, interval="1d", limit=cfg.klines_limit)
        except Exception as e:
            log(f"  klines fail {sym}: {e}")
            continue
        rows = [(int(k[0]), float(k[4]), float(k[7])) for k in kl
                if len(k) > 7 and int(k[6]) < now_ms]
        if len(rows) < cfg.min_history_days:
            continue
        idx = pd.to_datetime([r[0] for r in rows], unit="ms", utc=True)
        closes[base] = pd.Series([r[1] for r in rows], index=idx)
        qvols[base] = pd.Series([r[2] for r in rows], index=idx)
        if (i + 1) % 50 == 0:
            log(f"  fetched {i+1}/{len(syms)} symbols")
    close = pd.DataFrame(closes).sort_index()
    qvol = pd.DataFrame(qvols).reindex_like(close)
    return close, qvol, base_to_symbol


def min_trade_usdt(f, price):
    """Smallest order the exchange accepts for a symbol, in USDT."""
    return max(f.get("minNotional", 0.0) or 0.0, (f.get("minQty", 0.0) or 0.0) * price,
               (f.get("step", 0.0) or 0.0) * price)


def too_coarse(client, base_to_symbol, close, equity, max_lot_pct):
    """Coins whose smallest possible order is above max_lot_pct of equity. On a small
    account they could not be sized (BTC's minimum is about $100 on Binance), so the book
    skips them and holds the next-best coins instead."""
    filt = getattr(client, "_filters", None) or {}
    if not equity or equity <= 0 or max_lot_pct <= 0 or not filt:
        return []
    last = close.ffill().iloc[-1]
    out = []
    for base, sym in base_to_symbol.items():
        f, px = filt.get(sym), last.get(base)
        if f and px == px and px and min_trade_usdt(f, float(px)) > max_lot_pct * equity:
            out.append(base)
    return sorted(out)


def compute_targets(client, cfg, log=print, equity=None):
    """Compute current target weights. Returns (targets, info).

    targets : {exchange_symbol: weight}  (weight = signed fraction of equity)
    info    : diagnostics dict
    equity  : account equity in USDT; when given, coins too coarse for it are skipped
    """
    close, qvol, base_to_symbol = fetch_universe_klines(client, cfg, log)
    if close.shape[1] < 5 or close.shape[0] < cfg.min_history_days:
        raise RuntimeError(f"insufficient data: close shape {close.shape}")
    # a coin whose data stopped before the last closed day (delisted or halted) is not held
    stale = close.columns[close.iloc[-1].isna()]
    p = params_from(cfg)
    skip = too_coarse(client, base_to_symbol, close, equity, cfg.max_lot_pct)
    if skip:
        log(f"  skipping {len(skip)} coins too coarse for ${equity:,.0f}: {', '.join(skip[:12])}"
            + (" …" if len(skip) > 12 else ""))
    W, elig, scale = strategy.target_weights(close, qvol, p, exclude=skip)
    last = W.iloc[-1].drop(labels=stale, errors="ignore")
    last = last[last.abs() > 1e-6] * cfg.leverage
    gross = float(last.abs().sum())
    if gross > cfg.max_gross:                          # LEVERAGE can push past the cap
        last = last * (cfg.max_gross / gross)
        gross = cfg.max_gross
    targets = {base_to_symbol[b]: float(w) for b, w in last.items() if b in base_to_symbol}
    info = {
        "asof": str(close.index[-1].date()),
        "universe": int(close.shape[1]),
        "eligible": int(elig.iloc[-1].sum()),
        "n_targets": len(targets),
        "gross": round(gross, 3),
        "net": round(float(last.sum()), 3),
        "n_long": int((last > 0).sum()),
        "n_short": int((last < 0).sum()),
        "vol_scale": round(float(scale.iloc[-1]), 3),
        "skipped_small": len(skip),
    }
    return targets, info
