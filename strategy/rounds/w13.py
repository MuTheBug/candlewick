# eleventh search: what a forecast is worth before costs, and how fast it fades: profit of holding its plain portfolio from k hours after the decision on, for 4 hours at a time
import sys, numpy as np, engine2 as E2, rounds.w3 as W3, rounds.w11 as W11, rounds.w12 as W12
from rounds.w2 import A, B
G = W3.setup(); M, sh = W12.ready(G); hr = np.where((np.arange(G["n"]) + 1) % 4 == 0)[0]; hr = hr[(G["t"][hr] >= A) & (hr < G["n"] - 80)]; v = G["vol"] / 24 ** .5; f4 = np.vstack([G["pf"][4:] / G["pf"][:-4] - 1, np.full((4, v.shape[1]), np.nan)])
for spec in sys.argv[1:]:
    e = spec.startswith("e"); p = W11.blend(G, spec); U = np.isfinite(p) & G["U"] & np.isfinite(sh); X = {}
    x = np.where(U, p / (np.where(np.isfinite(sh), sh, 1.) if e else 1.), 0.); C, per = M; w = np.zeros_like(x)
    for t in hr:      # desired positions in risk units: with y-forecasts through the inverse, both without a bet on the market
        k = np.where(U[t])[0]; c = C[(t + 1) // per][np.ix_(k, k)]; z = x[t, k] if e else np.linalg.solve(c, x[t, k]); b = c.sum(1); z = z - b @ z / b.sum(); w[t, k] = z / np.sqrt(z @ c @ z)
    wv = w / np.where(np.isfinite(v), v * 2, np.nan); ac = [np.nansum(w[hr[:-j]] * w[hr[j:]], 1).mean() / np.nansum(w[hr] ** 2, 1).mean() for j in (1, 3, 6, 12, 42)]
    s = []
    for lag in (0, 4, 8, 12, 20, 32, 44, 68): r = np.nansum(np.nan_to_num(wv[hr]) * np.nan_to_num(f4[hr + lag]), 1); s.append(r.mean() / r.std() * (6 * 365) ** .5)
    print(f"{spec[:30]:30s} yearly Sharpe before costs of the 4 hours that begin 0, 4, 8, 12, 20, 32, 44, 68 h later: " + " ".join(f"{x:5.1f}" for x in s) + " | likeness to itself 4, 12, 24, 48, 168 h later: " + " ".join(f"{x:.2f}" for x in ac), flush=True)
