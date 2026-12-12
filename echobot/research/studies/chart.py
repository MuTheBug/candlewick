# echobot 2.0 vs 1.1.1: bot-rule replays, growth of 1 on a log scale.
import sys, numpy as np, pandas as pd, matplotlib
matplotlib.use("Agg"); import matplotlib.pyplot as plt, matplotlib.dates as mdates
P, out = sys.argv[1], sys.argv[2]
t0 = pd.Timestamp("2020-02-29", tz="UTC")
def norm(e): e = e[e.index >= t0]; return e / e.iloc[0]
v2 = norm(pd.read_pickle(f"{P}/v2_bot.pkl")["equity"])
v2l = norm(pd.read_pickle(f"{P}/v2_bot_tv0.4.pkl")["equity"])
v1 = norm(pd.read_pickle(f"{P}/res_C_first.pkl")["bot"])
TXT, TXT2, GRID = "#191919", "#666666", "#e6e6e6"
C1, C2, C3 = "#257de0", "#00b894", "#f47230"
fig, ax = plt.subplots(figsize=(10, 5.4), dpi=200)
fig.patch.set_facecolor("#ffffff"); ax.set_facecolor("#ffffff")
series = [(v2, C1, "echobot 2.0, default (80% target volatility)"),
          (v2l, C2, "echobot 2.0 at 40% target volatility"),
          (v1, C3, "echobot 1.1.1 as shipped, its luckier 2-day schedule")]
for s, col, lab in series:
    ax.plot(s.index, s.values, color=col, lw=2, label=lab, solid_capstyle="round")
ax.set_yscale("log"); ax.set_ylim(0.2, 1500)
ax.yaxis.set_major_formatter(matplotlib.ticker.FuncFormatter(lambda v, _: f"{v:g}x"))
ax.grid(True, which="major", color=GRID, lw=0.8); ax.grid(False, which="minor")
for sp in ("top", "right", "left"): ax.spines[sp].set_visible(False)
ax.spines["bottom"].set_color("#bdbdbd")
ax.tick_params(which="both", colors=TXT2, labelsize=9, length=0)
ax.xaxis.set_major_locator(mdates.YearLocator()); ax.xaxis.set_major_formatter(mdates.DateFormatter("%Y"))
split = pd.Timestamp("2025-01-01", tz="UTC")
ax.axvline(split, color="#9e9e9e", lw=1, ls=(0, (4, 3)))
ax.text(split, ax.get_ylim()[1] * 0.92, "  2025 on: held out while designing 2.0", color=TXT2, fontsize=9, va="top")
cd = pd.Timestamp("2020-03-13", tz="UTC"); y = v2.loc[cd]
ax.plot([cd], [y], marker="o", ms=8, color=C1, mec="#ffffff", mew=2, zorder=5)
ax.annotate("13 Mar 2020: -63% in one day\n(short 3x into the COVID rebound)", (cd, y), xytext=(36, -34),
            textcoords="offset points", color=TXT, fontsize=9, arrowprops=dict(arrowstyle="-", color="#9e9e9e", lw=1))
for s, col, lab in series:
    v = s.iloc[-1]
    ax.plot([s.index[-1]], [v], marker="o", ms=8, color=col, mec="#ffffff", mew=2, zorder=5)
    ax.annotate(f"{v:,.0f}x", (s.index[-1], v), xytext=(8, 0), textcoords="offset points", va="center", color=TXT, fontsize=9)
ax.set_xlim(t0, v2.index[-1] + pd.Timedelta(days=170))
ax.legend(loc="upper left", frameon=False, fontsize=9, labelcolor=TXT, handlelength=1.6)
ax.set_title("echobot 2.0 vs 1.1.1, each replayed with its own bot rules on 678 Binance perpetuals",
             color=TXT, fontsize=11, loc="left", pad=12)
fig.text(0.01, 0.01, "Growth of 1 (log scale) from the first trade, 29 Feb 2020, to 30 Nov 2026. 7 bps a side, real funding, "
         "delisted coins included. The other 1.1.1 schedule ended at 9x.", color=TXT2, fontsize=8)
fig.tight_layout(rect=(0, 0.03, 1, 1)); fig.savefig(out, facecolor="#ffffff")
print("saved", out, {lab[:30]: round(float(s.iloc[-1]), 1) for s, _, lab in series})
