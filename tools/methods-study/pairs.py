# Hold a coin only while a method says up (or down), or only while two methods agree: every state and
# every pair, on the biggest coins, as a portfolio with equal risk per coin.
#   python3 pairs.py <state panel prefix> <hours per bar> <max volume rank> <out.npz>
# Costs 0.075% a side on every change plus funding; a position's size is set when it opens, from the
# coin's volatility over the last 30 days. Writes daily returns [pair, day]. Prints 2020-23 only.
import sys
import numpy as np
import numba as nb


@nb.njit(parallel=True, cache=True)
def run(S, R, F, V, ok, bpd, pi, pj, cost, ND):
    """S [bar, coin, state]; V: volatility per bar of each coin; ok: tradable. A pair (i, i) is a single state."""
    T, N, _ = S.shape; NP = len(pi); out = np.zeros((NP, ND)); chg = np.zeros(NP); act = np.zeros(NP)
    for k in nb.prange(NP):
        a, b = pi[k], pj[k]
        for c in range(N):
            s = 0; w = 0.0
            for t in range(T):
                if s != 0:
                    x = s * w * (R[t, c] - F[t, c]); out[k, t // bpd] += x; act[k] += 1
                q = 0
                if ok[t, c]:
                    q = S[t, c, a]
                    if S[t, c, b] != q: q = 0
                if q != s:
                    d = t // bpd
                    if s != 0: out[k, d] -= cost * w; chg[k] += 1
                    if q != 0: w = 1.0 / V[t, c]; out[k, d] -= cost * w
                    s = q
    return out, chg, act


def load(prefix, tf, rank):
    S = np.load(prefix + '.npy', mmap_mode='r'); z = np.load(prefix + '_px.npz'); nm = open(prefix + '.txt').read().split('\n')[:-1]
    R, F = z['R'].astype(np.float64), z['F'].astype(np.float64); bpd = 24 // tf; L = 30 * bpd
    use = np.flatnonzero((z['rank'] <= rank).any(0) & z['liq'].any(0))
    S = np.ascontiguousarray(S[:, use]); R, F = R[:, use], F[:, use]; rk, lq = z['rank'][:, use], z['liq'][:, use]
    c1 = np.vstack([np.zeros((1, len(use))), np.cumsum(R, 0)]); c2 = np.vstack([np.zeros((1, len(use))), np.cumsum(R * R, 0)])
    e = np.arange(1, len(R) + 1); b = np.maximum(0, e - L); n = (e - b)[:, None]
    V = np.sqrt(np.maximum((c2[e] - c2[b]) / n - ((c1[e] - c1[b]) / n) ** 2, 0)) * bpd ** .5       # a day's volatility
    ok = (rk <= rank) & lq & (V > 1e-4)
    return S, R, F, V, ok, bpd, nm, use


def sharpe(x):
    s = x.std(-1, ddof=1); return np.where(s > 0, x.mean(-1) / np.where(s > 0, s, 1) * 365 ** .5, 0.0)


METHOD = {'smc': 'SMC/ICT', 'amt': 'Market profile', 'dow': 'Dow', 'harmonic': 'Harmonics', 'gann': 'Gann', 'vsa': 'VSA', 'ichi': 'Ichimoku', 'pnf': 'Point & figure',
          'fork': 'Pitchfork', 'wolfe': 'Wolfe', 'renko': 'Renko', 'range': 'Renko', 'flow': 'Order flow'}
method = lambda n: METHOD.get(n.split('|')[0].split('_')[0], 'plain')

if __name__ == '__main__':
    tf, rank = int(sys.argv[2]), int(sys.argv[3]); S, R, F, V, ok, bpd, nm, _ = load(sys.argv[1], tf, rank); n = len(nm)
    pi, pj = np.triu_indices(n); o, chg, act = run(S, R, F, V, ok, bpd, pi, pj, 0.00075, len(R) // bpd)
    np.savez(sys.argv[4], pnl=o.astype(np.float32), pi=pi, pj=pj, chg=chg, act=act, names=np.array(nm))
    A = slice(93, 1461); sr = sharpe(o[:, A]); yr = np.stack([sharpe(o[:, s]) for s in (slice(93, 366), slice(366, 731), slice(731, 1096), slice(1096, 1461))], 1)
    M = np.array([method(x) for x in nm]); sg = pi == pj
    print(f'==== {tf}h, top {rank} coins, 2020-04..2023-12: Sharpe of holding a coin while one method says so')
    for m in dict.fromkeys(M):
        k = np.flatnonzero(sg & (M[pi] == m)); k = k[np.argsort(-sr[k])]
        print(f'{m:15s} average {sr[k].mean():+.2f}   ' + '  '.join(f'{nm[pi[q]]} {sr[q]:+.2f}' for q in k[:5]))
    print('---- average Sharpe of pairs, by method (row, column), all sizes and readings together')
    U = [m for m in dict.fromkeys(M)]; print(' ' * 15 + ''.join(f'{u[:8]:>9s}' for u in U))
    for u in U:
        print(f'{u:15s}' + ''.join(f'{sr[~sg & (((M[pi] == u) & (M[pj] == v)) | ((M[pi] == v) & (M[pj] == u)))].mean():+9.2f}' for v in U))
    print(f'---- best 25 pairs of {(~sg).sum()} (share of pairs above zero {np.mean(sr[~sg] > 0):.0%})')
    for q in np.argsort(-np.where(sg, -9, sr))[:25]:
        a = max(sr[sg & (pi == pi[q])][0], sr[sg & (pi == pj[q])][0])
        print(f'  {nm[pi[q]]:26s} & {nm[pj[q]]:26s} {sr[q]:+.2f} (better one alone {a:+.2f})  by year ' + ' '.join(f'{x:+.2f}' for x in yr[q]) + f'  bars held {act[q] / max(1, chg[q]):.0f}')
