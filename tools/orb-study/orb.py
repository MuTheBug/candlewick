# Opening range breakout (ORB) on crypto perpetuals, 5m bars (docs/orb-study.md).
#
#   python3 -I orb.py <5m dir from dl5m.py> <1h panel dir (symbols.txt, qv.npy)> <funding dir> <out dir> [processes] [cost share]
#
# cost share 0 runs it with no fees, slippage or funding (to see what the costs take).
#
# Every day, at a session's open: the high and low of its first minutes are the range. The first
# 5m bar that trades past one side (not both in the same bar) triggers a stop order there; the
# position is then held until its stop, its target or the time limit. Every variant below is run
# on every coin, then counted only on days when the coin was one of the 10 most traded (quote
# volume of the 30 days before the month); BTC and ETH are also kept on their own.
#
# Variants (fixed before any result was seen; 1728 in all):
#   session   00:00 UTC (the daily open, also Tokyo's), London 08:00, New York 09:30 (local times,
#             daylight saving followed)
#   range     the first 5, 15, 30 or 60 minutes
#   hold      at most 4, 8 or 16 hours after the range closes (out at that bar's close)
#   stop      the other side of the range, or 0.25 x the daily ATR 14 (of the days before)
#   target    1R, 2R, 3R or none (the time limit)
#   way       follow the break, or fade it (the other side at the same price, the same distance)
#   filter    none; trend (only the side of the last daily close against its 50-day EMA);
#             narrow (the range under its median size, in daily ATRs, of the 60 days before)
# Costs: 0.055% fee and 0.02% slippage a side, funding paid or received at each funding time
# held, and a position cap of 2x equity at 1% risk (stops under 0.5% away are sized down, so a
# trade's R shrinks with them). R is in units of the risk at entry, capped to [-3, +10].
# Ties inside a 5m bar go against the trade: a stop and a target in one bar count as the stop,
# a stop in the entry bar counts, a target in the entry bar does not.
# Control: the same trade (side, stop distance in %, target in R, time limit) entered at the open
# of a random later bar of the same window, with the same tie rules.
import datetime as dt
import itertools, json, os, sys, warnings, zlib
from multiprocessing import Pool
from zoneinfo import ZoneInfo

import numpy as np
import pandas as pd

warnings.simplefilter('ignore', RuntimeWarning)

RAW, PANEL, FUND, OUT = sys.argv[1:5]
PROCS = int(sys.argv[5]) if len(sys.argv) > 5 else 4
COST = float(sys.argv[6]) if len(sys.argv) > 6 else 1.0
T0 = 1577836800                      # 2020-01-01 UTC
END = 1796083200                     # 2026-12-01 UTC
D = (END - T0) // 86400              # days
N5 = D * 288 + 400                   # 5m bars, with room for the last windows
FEE, SLIP, CAP = 0.00055, 0.0002, 0.005
SESSIONS = ['utc0', 'london', 'ny']
RANGES = [1, 3, 6, 12]               # 5m bars: 5, 15, 30, 60 minutes
HOLDS = [48, 96, 192]                # 5m bars after the range: 4, 8, 16 hours
STOPS = ['range', 'atr']
TARGETS = [1.0, 2.0, 3.0, 0.0]       # 0 = none
WAYS = ['follow', 'fade']
FILTERS = ['none', 'trend', 'narrow']
VARIANTS = list(itertools.product(SESSIONS, RANGES, HOLDS, STOPS, TARGETS, WAYS, FILTERS))
VIDX = {v: i for i, v in enumerate(VARIANTS)}
F = 8  # trades, R, R^2, longs, long R, wins, control trades, control R


def session_starts():
    out = {'utc0': np.arange(D) * 288}
    for name, (zone, h, m) in (('london', ('Europe/London', 8, 0)), ('ny', ('America/New_York', 9, 30))):
        z = ZoneInfo(zone)
        st = []
        for d in range(D):
            day = dt.datetime.fromtimestamp(T0 + d * 86400, dt.timezone.utc).date()
            t = dt.datetime(day.year, day.month, day.day, h, m, tzinfo=z).timestamp()
            st.append(int(t - T0) // 300)
        out[name] = np.array(st)
    return out


DAY_MONTH = np.array([(lambda x: (x.year - 2020) * 12 + x.month - 1)(dt.datetime.fromtimestamp(T0 + d * 86400, dt.timezone.utc))
                      for d in range(D)])


def first_true(mask, none):
    i = mask.argmax(1)
    return np.where(mask.any(1), i, none)


def simulate(ts, entry, dist, mult, kstart, Ow, Hw, Lw, Cw, absb, Fc):
    """Trades of side ts (+1/-1) entered at `entry` in column kstart; returns R (NaN = no trade)."""
    n, W = Hw.shape
    cols = np.arange(W)[None, :]
    stop = entry - ts * dist
    k0 = kstart[:, None]
    hit_s = np.where(ts[:, None] > 0, Lw <= stop[:, None], Hw >= stop[:, None]) & (cols >= k0)
    ks = first_true(hit_s, W)
    if mult > 0:
        tgt = entry + ts * mult * dist
        hit_t = np.where(ts[:, None] > 0, Hw >= tgt[:, None], Lw <= tgt[:, None]) & (cols > k0)
        kt = first_true(hit_t, W)
    else:
        tgt = entry
        kt = np.full(n, W)
    rows = np.arange(n)
    ksc = np.minimum(ks, W - 1)
    ktc = np.minimum(kt, W - 1)
    o_s = Ow[rows, ksc]
    o_t = Ow[rows, ktc]
    stop_fill = np.where(ks > kstart, np.where(ts > 0, np.minimum(stop, o_s), np.maximum(stop, o_s)), stop)
    tgt_fill = np.where(ts > 0, np.maximum(tgt, o_t), np.minimum(tgt, o_t))
    by_stop = (ks < W) & (ks <= kt)
    by_tgt = (kt < W) & (kt < ks)
    exit_px = np.where(by_stop, stop_fill, np.where(by_tgt, tgt_fill, Cw[:, -1]))
    kx = np.where(by_stop, ks, np.where(by_tgt, kt, W - 1))
    gross = ts * (exit_px - entry) / entry
    fund = -ts * (Fc[absb[rows, kx]] - Fc[absb[rows, np.minimum(kstart, W - 1)]])
    net = gross + COST * (fund - 2 * (FEE + SLIP))
    dfrac = dist / entry
    with np.errstate(divide='ignore', invalid='ignore'):
        R = net / dfrac * np.minimum(1.0, dfrac / CAP)
    return np.clip(R, -3, 10)


def one_coin(args):
    sym, elig_month, starts = args
    z = np.load(os.path.join(RAW, sym + '.npz'))
    t, v = z['t'], z['v'].astype(np.float64)
    k = (t - T0) // 300
    ok = (k >= 0) & (k < D * 288) & ((t - T0) % 300 == 0)
    O, H, L, C = (np.full(N5, np.nan) for _ in range(4))
    for arr, j in ((O, 0), (H, 1), (L, 2), (C, 3)):
        arr[k[ok]] = v[ok, j]
    # Daily bars (UTC) from the 5m bars, and what is known before each day.
    dH = np.nanmax(H[:D * 288].reshape(D, 288), 1) if ok.any() else np.full(D, np.nan)
    dL = np.nanmin(L[:D * 288].reshape(D, 288), 1)
    dC = C[:D * 288].reshape(D, 288)[:, -1]
    pc = np.r_[np.nan, dC[:-1]]
    tr = np.nanmax(np.c_[dH - dL, np.abs(dH - pc), np.abs(dL - pc)], 1)
    atr = pd.Series(tr).rolling(14, min_periods=14).mean().to_numpy()
    ema = pd.Series(dC).ewm(span=50, adjust=False, min_periods=50).mean().to_numpy()
    atr_prev = np.r_[np.nan, atr[:-1]]
    up_prev = np.r_[np.nan, (dC > ema).astype(float)[:-1]]
    up_prev[np.r_[True, np.isnan(ema[:-1]) | np.isnan(dC[:-1])]] = np.nan
    # Funding: Fc[k] = the rates of the funding times at or before 5m bar k.
    Fc = np.zeros(N5)
    fp = os.path.join(FUND, sym + '.npz')
    if os.path.exists(fp):
        f = np.load(fp)
        g = (f['t'] - T0) // 300
        m = (g >= 0) & (g < N5)
        np.add.at(Fc, g[m], f['r'][m])
        Fc = np.cumsum(Fc)
    elig = elig_month[DAY_MONTH]
    mo = DAY_MONTH
    rng = np.random.default_rng(zlib.crc32(sym.encode()))
    univ = np.zeros((len(VARIANTS), 84, F))
    alone = np.zeros((len(VARIANTS), 84, 2), dtype=np.float32)

    def add(vi, mask, R, ts, Rc, has_c):
        for target, sel in ((univ, mask & elig), (None, mask)):
            mm = mo[sel]
            r = R[sel]
            if target is None:
                alone[vi, :, 0] += np.bincount(mm, minlength=84)[:84]
                alone[vi, :, 1] += np.bincount(mm, weights=r, minlength=84)[:84]
                continue
            lg = ts[sel] > 0
            target[vi, :, 0] += np.bincount(mm, minlength=84)[:84]
            target[vi, :, 1] += np.bincount(mm, weights=r, minlength=84)[:84]
            target[vi, :, 2] += np.bincount(mm, weights=r * r, minlength=84)[:84]
            target[vi, :, 3] += np.bincount(mm[lg], minlength=84)[:84]
            target[vi, :, 4] += np.bincount(mm[lg], weights=r[lg], minlength=84)[:84]
            target[vi, :, 5] += np.bincount(mm[r > 0], minlength=84)[:84]
            c = has_c[sel]
            target[vi, :, 6] += np.bincount(mm[c], minlength=84)[:84]
            target[vi, :, 7] += np.bincount(mm[c], weights=Rc[sel][c], minlength=84)[:84]

    for sess in SESSIONS:
        st = starts[sess]
        for R_ in RANGES:
            Wmax = R_ + max(HOLDS)
            idx_full = st[:, None] + np.arange(Wmax)[None, :]
            Hf, Lf = H[idx_full], L[idx_full]
            RH = Hf[:, :R_].max(1)
            RL = Lf[:, :R_].min(1)
            ratio = (RH - RL) / atr_prev
            med = pd.Series(ratio).shift(1).rolling(60, min_periods=20).median().to_numpy()
            narrow = ratio < med
            for hold in HOLDS:
                W = R_ + hold
                absb = idx_full[:, :W]
                Ow, Hw, Lw, Cw = O[absb], H[absb], L[absb], C[absb]
                valid = ~(np.isnan(Ow).any(1) | np.isnan(Hw).any(1) | np.isnan(Lw).any(1) | np.isnan(Cw).any(1))
                ku = first_true(Hw[:, R_:] > RH[:, None], hold)
                kd = first_true(Lw[:, R_:] < RL[:, None], hold)
                has = valid & (np.minimum(ku, kd) < hold) & (ku != kd) & (RH > RL) & np.isfinite(atr_prev)
                side = np.where(ku < kd, 1.0, -1.0)
                ke = np.minimum(ku, kd) + R_
                rows = np.arange(D)
                o_e = Ow[rows, np.minimum(ke, W - 1)]
                entry = np.where(side > 0, np.maximum(RH, o_e), np.minimum(RL, o_e))
                # Control entry: the open of a random later bar of the window.
                lo = ke + 1
                has_c = has & (lo <= W - 1)
                kc = np.where(has_c, lo + (rng.random(D) * np.maximum(W - 1 - lo + 1, 1)).astype(int), W - 1)
                kc = np.minimum(kc, W - 1)
                entry_c = Ow[rows, kc]
                for stop in STOPS:
                    dist = np.where(side > 0, entry - RL, RH - entry) if stop == 'range' else 0.25 * atr_prev
                    good = has & (dist > 0) & np.isfinite(dist)
                    for way in WAYS:
                        ts = side if way == 'follow' else -side
                        dc = dist / entry * entry_c
                        for mult in TARGETS:
                            Rr = simulate(ts, entry, np.where(good, dist, entry), mult, ke, Ow, Hw, Lw, Cw, absb, Fc)
                            Rc = simulate(ts, entry_c, np.where(good, dc, entry_c), mult, kc, Ow, Hw, Lw, Cw, absb, Fc)
                            g2 = good & np.isfinite(Rr)
                            hc = has_c & g2 & np.isfinite(Rc)
                            for flt in FILTERS:
                                if flt == 'none':
                                    mask = g2
                                elif flt == 'trend':
                                    mask = g2 & np.isfinite(up_prev) & (((ts > 0) & (up_prev == 1)) | ((ts < 0) & (up_prev == 0)))
                                else:
                                    mask = g2 & narrow
                                add(VIDX[(sess, R_, hold, stop, mult, way, flt)], mask, np.nan_to_num(Rr), ts, np.nan_to_num(Rc), hc)
    return sym, univ, alone


if __name__ == '__main__':
    os.makedirs(OUT, exist_ok=True)
    syms_panel = [l.strip() for l in open(os.path.join(PANEL, 'symbols.txt'))]
    qv = np.load(os.path.join(PANEL, 'qv.npy'), mmap_mode='r')
    rank = np.full((84, qv.shape[1]), 10 ** 6)
    for m in range(1, 84):
        s = int((dt.datetime(2020 + m // 12, m % 12 + 1, 1, tzinfo=dt.timezone.utc).timestamp() - T0) // 3600)
        vol = np.nan_to_num(np.asarray(qv[max(0, s - 720):s], float)).sum(0)
        o = np.argsort(-vol)
        rank[m, o] = np.arange(len(o))
    coins = sorted(f[:-4] for f in os.listdir(RAW) if f.endswith('.npz'))
    starts = session_starts()
    jobs = [(c, (rank[:, syms_panel.index(c)] < 10) if c in syms_panel else np.zeros(84, bool), starts) for c in coins]
    univ = np.zeros((len(VARIANTS), 84, F))
    alone = np.zeros((len(coins), len(VARIANTS), 84, 2), dtype=np.float32)
    with Pool(PROCS) as pool:
        for i, (sym, u, a) in enumerate(pool.imap(one_coin, jobs)):
            univ += u
            alone[coins.index(sym)] = a
            print(f'{i + 1}/{len(coins)} {sym}: {u[..., 0].sum() / len(VARIANTS):.0f} trades a variant in the top 10', flush=True)
    np.save(os.path.join(OUT, 'orb_top10.npy'), univ)
    np.save(os.path.join(OUT, 'orb_coins.npy'), alone)
    json.dump({'variants': VARIANTS, 'coins': coins,
               'fields': ['trades', 'R', 'R2', 'longs', 'longR', 'wins', 'controlTrades', 'controlR']},
              open(os.path.join(OUT, 'orb_meta.json'), 'w'))
    print('done', flush=True)
