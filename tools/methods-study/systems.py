# Turns signal systems (trigger + optional confirmation + exit) into daily account returns, to see what
# they add to Echo's daily book.
#   python3 systems.py <panel dir> <funding dir> <systems.json> <out.npz> [processes]
# systems.json: [{"name", "tf", "method", "setup", "size", "exit", "need": [[reading, htf, size], ...], "rank": 20}, ...]
# need: the reading must agree with the trade (sign), read on this timeframe (htf 0) or a higher one.
# Writes pnl[system, day since 2020] in units of risk per trade, gross exposure, and trade counts.
import json, os, sys, time, zlib
from multiprocessing import Pool
import numpy as np
import bars, methods
from core import breakout, daily_pnl, prev, rmax, rmin

ND = 60624 // 24
EXITS = {'own': 0, '2R': 1, 'trail': 2, 'exit': 3}
MK = {}


def extra(B, X):
    return {'ema200_side': X.side200.astype(float), 'delta_z': np.nan_to_num(X.z)}


def coin(args):
    panel, fund, j, S = args
    H = bars.Hours(panel, fund, j); mr = max(s['rank'] for s in S)
    if H.n == 0 or not ((H.roll >= bars.MIN_30D) & (H.rank <= mr)).any():
        return None
    pnl = np.zeros((len(S), ND + 2)); gr = np.zeros((len(S), ND + 2)); cnt = np.zeros(len(S)); cache = {}

    def get(tf, size):
        if (tf, size) not in cache:
            if tf not in cache:
                B = bars.Bars(H, tf); cache[tf] = (B, methods.Ctx(B, H, {z: MK[tf][z][B.hour // tf] for z in range(3)}))
            B, X = cache[tf]; L, st = methods.signals(X, size); st = {**st, **extra(B, X)}
            cache[(tf, size)] = ({(m, s): (q, x) for m, s, q, x in L}, st)
        return cache[(tf, size)]
    for k, s in enumerate(S):
        tf = s['tf']; sig, _ = get(tf, s['size']); B, X = cache[tf]
        if s['method'] == 'Breakout':
            nb = int(s['setup'].split()[0]); g = breakout(B.c, prev(rmax(B.h, nb)), prev(rmin(B.l, nb)))
            i = np.flatnonzero(g); d = g[i].astype(np.int64); e = np.zeros(len(i))
            L = [i, d, B.c[i] - d * 2 * X.at[i], np.full(len(i), np.nan), e, e.astype(np.int64)]; xs = np.zeros(B.n)
        else:
            L, xs = sig[(s['method'], s['setup'])]
        rank = H.rank[(np.arange(B.n) + 1) * tf - 1]
        ok = (B.liq & (rank <= s['rank']))[L[0]]
        for rd, ht, sz in s.get('need', []):
            t = ht or tf; f = get(t, sz)[1][rd]
            if t != tf:
                b = cache[t][0]; w = np.searchsorted(b.hour + t, B.hour + tf, side='right') - 1
                f = np.where(w >= 0, f[np.maximum(w, 0)], 0.0)
            ok &= f[L[0]] * L[1] > 0
        cnt[k] = daily_pnl(B.o, B.h, B.l, B.c, X.at, B.FA, B.FM, ok, B.day, *L, EXITS[s['exit']], xs, 1.0, pnl[k], gr[k])
    return pnl, gr, cnt


def run(panel, fund, S, procs=4):
    P = bars.open_panel(panel)
    for tf in {s['tf'] for s in S} | {h for s in S for _, h, _ in s.get('need', []) if h}:
        if tf not in MK: MK[tf] = methods.dow_market(panel, fund, tf)
    js = sorted(range(len(P['syms'])), key=lambda j: zlib.crc32(str(j).encode()))
    pnl = np.zeros((len(S), ND + 2)); gr = np.zeros_like(pnl); cnt = np.zeros(len(S))
    coin((panel, fund, P['syms'].index('BTCUSDT'), S))
    with Pool(procs) as pool:
        for r in pool.imap_unordered(coin, [(panel, fund, j, S) for j in js], chunksize=2):
            if r is not None: pnl += r[0]; gr += r[1]; cnt += r[2]
    return pnl[:, :ND], gr[:, :ND], cnt


def scaled(p, tv=0.8, lb=30, cap=0.04, g=None, gross=None):
    """Daily returns at a volatility target: the risk per trade follows the system's own last 30 days,
    one day late, at most `cap` of the account a trade (and at most `gross` times the account in all)."""
    out = np.zeros_like(p); r = 0.0
    for t in range(len(p)):
        q = r
        if gross and g is not None and g[t] * q > gross: q = gross / g[t]
        out[t] = p[t] * q
        a = max(0, t - lb + 1); w = p[a:t + 1]; s = w.std(ddof=1) * 365 ** .5 if len(w) >= 15 else 0.0
        r = min(cap, tv / s) if s > 0 else 0.0
    return out


if __name__ == '__main__':
    t = time.time(); S = json.load(open(sys.argv[3]))
    p, g, n = run(sys.argv[1], sys.argv[2], S, int(sys.argv[5]) if len(sys.argv) > 5 else 4)
    np.savez(sys.argv[4], pnl=p, gross=g, n=n, names=np.array([s['name'] for s in S]))
    print(f'{len(S)} systems, {time.time() - t:.0f}s')
