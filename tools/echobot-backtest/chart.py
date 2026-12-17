# Equity curves of echobot as shipped (with positioning data), log scale.
import sys, runpy, numpy as np, pandas as pd, matplotlib
matplotlib.use("Agg"); import matplotlib.pyplot as plt, matplotlib.dates as mdates
out = sys.argv[1]
sys.argv = ["bt.py", "data", "lib", "--ls", "ls", "--every", "2"]
g = runpy.run_path("scripts/bt.py", run_name="__main__")
a, T, idx, start = g["a"], g["T"], g["idx"], g["start"]
curves = {}
for ph in (0, 1):
    a.phase = ph
    e, info = g["run_bot"](T, 2, a.band, a.trail, a.breaker, g["cps"])
    curves[ph] = (e[idx >= start] / e[idx >= start].iloc[0], info)
res = (1 + g["sim"]["net"][idx >= start]).cumprod()
TXT, TXT2, GRID = "#191919", "#666666", "#e6e6e6"
C1, C2, C3 = "#257de0", "#f47230", "#00b894"
fig, ax = plt.subplots(figsize=(10, 5.4), dpi=200)
fig.patch.set_facecolor("#ffffff"); ax.set_facecolor("#ffffff")
series = [(res, C1, "Signal alone: daily, no risk rules"),
          (curves[0][0], C2, "Bot as shipped, one 2-day schedule"),
          (curves[1][0], C3, "Bot as shipped, the same schedule one day later")]
for s, col, lab in series:
    ax.plot(s.index, s.values, color=col, lw=2, label=lab, solid_capstyle="round")
ax.set_yscale("log")
ax.yaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: f"{v:g}x"))
ax.grid(True, which="major", color=GRID, lw=0.8); ax.grid(False, which="minor")
for sp in ("top", "right", "left"): ax.spines[sp].set_visible(False)
ax.spines["bottom"].set_color("#bdbdbd")
ax.tick_params(which="both", colors=TXT2, labelsize=9, length=0)
ax.xaxis.set_major_locator(mdates.YearLocator()); ax.xaxis.set_major_formatter(mdates.DateFormatter("%Y"))
split = pd.Timestamp("2025-01-01", tz="UTC")
ax.axvline(split, color="#9e9e9e", lw=1, ls=(0, (4, 3)))
ax.text(split, ax.get_ylim()[1] * 0.92, "  2025 on: data the authors held out", color=TXT2, fontsize=9, va="top")
bd = [t for t, ev in curves[1][1]["events"] if ev.startswith("breaker")]
if bd:
    y = curves[1][0].loc[bd[0]]
    ax.plot([bd[0]], [y], marker="o", ms=8, color=C3, mec="#ffffff", mew=2, zorder=5)
    ax.annotate("45% circuit breaker fires:\nflat from here until /resume", (bd[0], y), xytext=(20, -38),
                textcoords="offset points", color=TXT, fontsize=9, arrowprops=dict(arrowstyle="-", color="#9e9e9e", lw=1))
ends = sorted([(s.iloc[-1], col, lab, s) for s, col, lab in series], key=lambda x: -x[0])
for v, col, lab, s in ends:
    ax.plot([s.index[-1]], [v], marker="o", ms=8, color=col, mec="#ffffff", mew=2, zorder=5)
    ax.annotate(f"{v:,.0f}x", (s.index[-1], v), xytext=(8, 0), textcoords="offset points", va="center", color=TXT, fontsize=9)
ax.set_xlim(idx[idx >= start][0], idx[-1] + pd.Timedelta(days=150))
leg = ax.legend(loc="upper left", frameon=False, fontsize=9, labelcolor=TXT, handlelength=1.6)
ax.set_title("echobot 1.1.1 on 678 Binance perpetuals (delisted ones included), 7 bps a side, real funding",
             color=TXT, fontsize=11, loc="left", pad=12)
fig.text(0.01, 0.01, "Growth of 1 (log scale), April 2020 to November 2026. Settings as shipped: 2x leverage, rebalance every 2 days, "
         "throttle at -25%, breaker at -45%.", color=TXT2, fontsize=8)
fig.tight_layout(rect=(0, 0.03, 1, 1)); fig.savefig(out, facecolor="#ffffff")
print("saved", out, {k: round(float(v[0].iloc[-1]), 2) for k, v in curves.items()}, round(float(res.iloc[-1]), 1))
