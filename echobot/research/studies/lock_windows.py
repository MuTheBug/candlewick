# Echo on $200: keep compounding (as now) vs lock profit away each day. Bot-exact replay (echobot's
# own targets, 10% band, $5 min order, real funding), from every 3rd start day since 2022, 1 year each.
# usage: python3 -I bank.py REPO DATA
import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1] + "/echobot/research"); sys.path.insert(0, sys.argv[1] + "/echobot/bot")
import backtest_bot as bb, strategy
c, qv, F = bb.load(sys.argv[2])
R, Fm, px, idx = c.pct_change(fill_method=None).to_numpy(), F.to_numpy(), c.to_numpy(), c.index
W, _, _ = strategy.target_weights(c, qv, strategy.Params()); T = W.where(c.notna(), 0.0).to_numpy()
def run(d0, days, cost_bps, keep, budget=200.0, band=0.10, min_order=5.0):
    """keep: share of each new high above the budget left in the trading money (1 = compounding)."""
    cps = cost_bps / 1e4; E, banked, h, hw = budget, 0.0, np.zeros(T.shape[1]), budget
    tot = np.empty(days); bk = np.empty(days); bank_days = 0
    for k, d in enumerate(range(d0, d0 + days)):
        if k > 0:
            r, f = np.nan_to_num(R[d]), np.nan_to_num(Fm[d]); pnl, fu = float(h @ r), float(h @ f)
            E *= 1.0 + pnl - fu
            if E <= 1.0: tot[k:] = banked; bk[k:] = banked; return tot, bk, bank_days
            h = h * (1.0 + r) / (1.0 + pnl); h[~np.isfinite(px[d]) & (h != 0)] = 0.0
            if keep < 1.0 and E > hw:                 # lock part of the new profit away
                take = (E - hw) * (1.0 - keep); hw = E - take
                h = h * E / (E - take); E -= take; banked += take; bank_days += 1
        tgt = T[d]; floor = min_order / max(E, 1e-9); delta = tgt - h
        is_close = (tgt == 0) & (h != 0); is_new = (h == 0) & (tgt != 0)
        other = ~is_close & ~is_new & ((tgt != 0) | (h != 0))
        trade = is_close | (is_new & (np.abs(delta) >= floor)) | (other & (np.abs(delta) >= np.maximum(floor, band * np.abs(tgt))))
        dq = np.where(trade, delta, 0.0); E *= 1 - np.abs(dq).sum() * cps; h = h + dq
        tot[k] = E + banked; bk[k] = banked
    return tot, bk, bank_days
t22 = int(np.searchsorted(idx, pd.Timestamp("2022-01-01", tz="UTC"))); Y = 365
starts = list(range(t22, len(idx) - Y, 3))
print(f"$200 start, {len(starts)} start days 2022-01-01..{idx[starts[-1]].date()}, 1 year each")
print("rule                              cost | 1 year later: median  10th pct  below $200  below $100 | locked away: median | days that added to it | worst drop of the total")
for cost in (7.0, 4.0):
    for keep, lab in ((1.0, "compound (as now)"), (0.0, "lock all profit above $200"), (0.5, "lock half of each new profit"), (0.25, "lock 3/4 of each new profit")):
        ends, bks, bdays, dds = [], [], [], []
        for d0 in starts:
            tot, bk, nb = run(d0, Y, cost, keep)
            ends.append(tot[-1]); bks.append(bk[-1]); bdays.append(nb / Y)
            dds.append((tot / np.maximum.accumulate(tot) - 1).min())
        e = np.array(ends)
        print(f"{lab:<33} {cost:>2.0f} | ${np.median(e):7.0f}  ${np.percentile(e,10):6.0f}   {np.mean(e<200)*100:5.1f}%     {np.mean(e<100)*100:5.1f}%  |"
              f" ${np.median(bks):6.0f}              | {np.mean(bdays)*100:4.0f}%                 | {np.median(dds)*100:4.0f}% median, {np.min(dds)*100:4.0f}% worst", flush=True)
