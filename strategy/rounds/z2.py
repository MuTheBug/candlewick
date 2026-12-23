# fourteenth search, idea 2: prices around the payment of funding, 5-minute closes of the 200 coins over $3M, 2020-07..2023-12. usage: UNI=wide z2.py
import os; os.environ.setdefault("UNI", "wide")
import numpy as np, pandas as pd, engine2 as E2
G = E2.load("2024-01-01"); n, N = G["c"].shape; t = pd.DatetimeIndex(G["t"]); F = [f"c{m}" for m in range(5, 61, 5)]; M = E2.minutes(G, F + ["m1", "m2", "m3"]); f = G["fund"]; U = G["U"]
# funding f[t] is what was paid at the close of hour t (stamp t). C(k): price k*5 minutes from that moment
def price(off):      # off in minutes, multiple of 5; 0 = the last price before the payment
    h, m = divmod(off - 1, 60); m += 1; x = np.asarray(M[f"c{m}"], float); h = h + 1; o = np.full((n, N), np.nan); (o.__setitem__(slice(None, n - h), x[h:]) if h > 0 else o.__setitem__(slice(-h, None), x[: n + h] if h < 0 else x)); return o
OFF = (-240, -120, -60, -30, -15, -5, 0, 5, 10, 15, 30, 60, 120, 240); P = {k: price(k) for k in OFF}; one = np.full((n, N), np.nan); one[:-1] = np.asarray(M["m1"], float)[1:]; two = np.full((n, N), np.nan); two[:-1] = np.asarray(M["m2"], float)[1:]
k = U & (f != 0) & (t >= "2020-07-01")[:, None]; print("payments", k.sum()); mk = {}
def seg(a, b): r = np.log(b / a); m = np.nanmedian(np.where(U, r, np.nan), 1); return (r - m[:, None]) * 1e4
S = [("-4h..-2h", P[-240], P[-120]), ("-2h..-1h", P[-120], P[-60]), ("-60..-30", P[-60], P[-30]), ("-30..-15", P[-30], P[-15]), ("-15..-5", P[-15], P[-5]), ("-5..0", P[-5], P[0]), ("0..1", P[0], one), ("1..2", one, two), ("2..5", two, P[5]), ("5..15", P[5], P[15]), ("15..30", P[15], P[30]), ("30..60", P[30], P[60]), ("1h..2h", P[60], P[120]), ("2h..4h", P[120], P[240])]; R = {q: seg(a, b) for q, a, b in S}
B = [(-1, -1e-2), (-1e-2, -5e-3), (-5e-3, -2.5e-3), (-2.5e-3, -1e-3), (-1e-3, -5e-4), (-5e-4, 5e-4), (5e-4, 1e-3), (1e-3, 2.5e-3), (2.5e-3, 1)]
print("less the median coin, basis points; funding paid by longs, in bps (negative: longs are paid)"); print(f"{'funding':>16s} {'times':>7s} {'mean':>6s} | " + " ".join(f"{q:>9s}" for q, _, _ in S))
for a, b in B: q = k & (f >= a) & (f < b); print(f"{a * 1e4:7.0f}..{b * 1e4:5.0f} {q.sum():8d} {f[q].mean() * 1e4:6.1f} | " + " ".join(f"{np.nanmean(np.clip(R[s][q], -1000, 1000)):+5.1f}±{np.nanstd(np.clip(R[s][q], -1000, 1000)) / max(q.sum(), 1) ** .5:3.1f}" for s, _, _ in S))
for y in (2021, 2022, 2023):
    for a, b in ((-1, -5e-3), (-5e-3, -1e-3), (1e-3, 1)): q = k & (f >= a) & (f < b) & (t.year == y)[:, None]; print(f"{y} {a * 1e4:7.0f}..{b * 1e4:5.0f} {q.sum():6d} | " + " ".join(f"{np.nanmean(np.clip(R[s][q], -1000, 1000)):+5.1f}±{np.nanstd(np.clip(R[s][q], -1000, 1000)) / max(q.sum(), 1) ** .5:3.1f}" for s, _, _ in S))
