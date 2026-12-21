"""What an account of a given size would really get: 5 USDT minimum order, BTC/ETH lot sizes, 5.5 bps Bybit fee.
usage: accounts.py SIZE   (rule chosen on train+2024; the holdout column is reporting only)"""
import sys
import numpy as np
import engine as E, signals as S, live as V
def run(P, W, m, money, keep=None, fee=5.5e-4, min_order=5.0, band=.2):
    idx = np.where(m)[0]; r, f, slip, px = P["r"], P["fund"], P["slip"], P["exec"]; N = W.shape[1]; q = np.zeros(N); eq = money; out = []; held = []
    lot = np.zeros(N); lot[P["btc"]], lot[P["eth"]] = .001, .01
    for t in idx:
        w = np.where(P["tradable"][t], W[t], 0.0); p = np.nan_to_num(px[t]); mn = np.maximum(min_order, lot * p)
        if keep is not None:                                   # small accounts: drop what is too small, give its exposure to the rest
            g = np.abs(w).sum()
            for _ in range(60):
                bad = (w != 0) & (np.abs(w) * eq < mn * keep)
                if not bad.any(): break
                k = np.where(bad)[0]; w[k[np.argsort(np.abs(w[k]) * eq / mn[k])[: max(1, len(k) // 3)]]] = 0
                s = np.abs(w).sum(); w = w * min(g / s, 1.5) if s > 0 else w
        tgt = w * eq; cur = q; d = tgt - cur
        go = np.where(tgt == 0, cur != 0, np.where((cur == 0) | (np.sign(cur) != np.sign(tgt)), np.abs(tgt) >= mn, (np.abs(d) >= mn) & (np.abs(d) > band * np.abs(tgt))))
        flip = (cur != 0) & (tgt != 0) & (np.sign(cur) != np.sign(tgt)) & ~go
        new = np.where(go, np.where(lot > 0, np.trunc(tgt / np.maximum(lot * p, 1e-9)) * lot * p, tgt), np.where(flip, 0, cur))
        c = (np.abs(new - cur) * (fee + slip[t])).sum(); pnl = (new * (r[t] - f[t])).sum() - c
        out.append(pnl / eq); eq = eq + pnl; q = new * (1 + r[t]); held.append((new != 0).sum())
        if eq < 10: out += [0] * (len(idx) - len(out)); break
    return np.array(out), np.mean(held)
if __name__ == "__main__":
    money = float(sys.argv[1]); P = S.prep(E.load()); L = V.live_panel(P, np.load(f"{E.D}/rv4.npz")["rv4"]); W = V.finish(L, np.load(f"{E.D}/live_w0.npz")["W0"])
    for keep in (None, 1.0, 1.5):
        o = []
        for sp in ("train", "valid", "holdout"):
            x, h = run(P, W, E.mask(P, sp), money, keep); st = E.stats(x); o.append(f"{sp} SR {st['sharpe']:.2f} CAGR {st['cagr']:.0%} DD {st['mdd']:.0%} ({h:.0f} coins)")
        print(f"${money:,.0f} {'drop small' if keep is None else f'refocus x{keep}'}:", " | ".join(o), flush=True)
