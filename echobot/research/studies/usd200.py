# What does echobot 2.0 do with $200? Replays the bot at $200 (min order $5), then, from every
# start day since 2022, follows a $200 account for 1 day / 1 week / 1 month / 3 months / 1 year.
import sys, numpy as np, pandas as pd, warnings
warnings.filterwarnings("ignore")
sys.path.insert(0, sys.argv[1]); sys.path.insert(0, sys.argv[1] + "/../bot")
import backtest_bot as bb, strategy
c, qv, F = bb.load(sys.argv[2])
R, Fm, px, idx = c.pct_change(fill_method=None).to_numpy(), F.to_numpy(), c.to_numpy(), c.index
t22 = pd.Timestamp("2022-01-01", tz="UTC")
def run(tv, excl):
    W, _, _ = strategy.target_weights(c, qv, strategy.Params(target_vol=tv), exclude=excl)
    W = W.where(c.notna(), 0.0)
    eq, _ = bb.replay(W.to_numpy(), R, Fm, px, idx, equity=200.0, band=0.10, min_order=5.0, cost_bps=7.0)
    return eq.pct_change().dropna()
print("start $200, every start day from 2022-01-01 (7 bps, real funding, $5 min order)")
print("setting                     | avg $/day 1st month | day>=+$2 | week>=+$2 | month>=+$2 | 3 months>=+$2 | year>=+$2 | year: median end | P(end<$100)")
for tv, excl, lab in [(0.8, [], "80% vol, all coins"), (0.8, ["BTC"], "80% vol, no BTC"), (0.8, ["BTC", "ETH", "SOL", "BNB"], "80% vol, no BTC/ETH/SOL/BNB"),
                      (0.6, ["BTC"], "60% vol, no BTC"), (1.0, ["BTC"], "100% vol, no BTC")]:
    r = run(tv, excl); r = r[r.index >= t22]
    lr = np.log1p(r.to_numpy())
    cs = np.concatenate([[0], np.cumsum(lr)])
    def win(n):
        g = np.exp(cs[n:] - cs[:-n]) - 1; return g
    d1, w1, m1, m3, y1 = (win(n) for n in (1, 7, 30, 91, 365))
    first_month_avg = (200 * m1 / 30).mean()
    print(f"{lab:<28}| ${first_month_avg:5.2f}              | {np.mean(d1 >= .01)*100:4.0f}%    | {np.mean(w1 >= .01)*100:4.0f}%     | {np.mean(m1 >= .01)*100:4.0f}%      | {np.mean(m3 >= .01)*100:4.0f}%         | {np.mean(y1 >= .01)*100:4.0f}%    | ${np.median(200*(1+y1)):6.0f}         | {np.mean(y1 < -0.5)*100:4.1f}%", flush=True)
    if lab == "80% vol, no BTC":
        print(f"{'':28}  days <= -$2: {np.mean(d1 <= -.01)*100:.0f}% · worst day ${200*d1.min():.0f} · worst month ${200*m1.min():.0f} · 2025-26 only: month>=+$2 {np.mean(win(30)[-(len(r[r.index>=pd.Timestamp('2025-01-01',tz='UTC')])-29):] >= .01)*100:.0f}%")
