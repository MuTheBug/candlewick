import sys, numpy as np, pandas as pd
P = sys.argv[1]
rng = np.random.default_rng(42)
print("1-year block bootstrap (30-day blocks, 5000 paths) of the bot's daily returns since 2022-01-01")
print("target vol | median | 10th pct | 90th pct | P(loss) | P(drawdown worse than -50%) | P(-80%)")
for tv, f in [("40%", "v2_bot_tv0.4.pkl"), ("60%", "v2_bot_tv0.6.pkl"), ("80%", "v2_bot.pkl"), ("100%", "v2_bot_tv1.0.pkl")]:
    e = pd.read_pickle(f"{P}/{f}")["equity"]
    r = e.pct_change().dropna(); r = r[r.index >= pd.Timestamp("2022-01-01", tz="UTC")].to_numpy()
    N, B, H = 5000, 30, 365
    outs, dd50, dd80 = [], 0, 0
    for _ in range(N):
        starts = rng.integers(0, len(r) - B, size=H // B + 1)
        path = np.concatenate([r[s:s + B] for s in starts])[:H]
        eq = np.cumprod(1 + path); mdd = (eq / np.maximum.accumulate(eq) - 1).min()
        outs.append(eq[-1] - 1); dd50 += mdd <= -0.5; dd80 += mdd <= -0.8
    o = np.array(outs)
    print(f"{tv:>10} | {np.median(o)*100:+6.0f}% | {np.percentile(o,10)*100:+6.0f}% | {np.percentile(o,90)*100:+7.0f}% | {np.mean(o<0)*100:5.1f}% | {dd50/N*100:5.1f}% | {dd80/N*100:4.1f}%")
