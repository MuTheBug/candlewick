# for the two safeguards of 0.27.0 (SAFEGUARDS.md): what a $200 account at Max held in twelve hours of the hardest crashes of 2021-2025, and the minutes of those coins.
# usage: UNI=all DATA=data/new END=2026-12-22 PART=1|2|3 b1.py      then: b1.py minutes      (writes data/crash)
import os, sys; os.environ.setdefault("UNI", "all"); ARGS = sys.argv[1:]; sys.argv = ["z63.py", "grow", "both", "100"]
import io, pickle, time, urllib.request, zipfile; from concurrent.futures import ThreadPoolExecutor
import numpy as np, pandas as pd, rounds.z63 as Q
D = "data/crash/"; K = {"Low": .5, "Medium": .75, "Normal": 1., "High": 1.5, "Max": 2.}
HOURS = {1: ("2021-09-07 14:00", "2021-09-07 15:00", "2021-12-04 04:00", "2021-12-04 05:00", "2022-05-11 12:00"), 2: ("2024-03-05 19:00", "2024-12-09 21:00"), 3: ("2025-02-03 01:00", "2025-02-03 02:00", "2025-10-10 20:00", "2025-10-10 21:00", "2025-10-10 22:00")}
def pick(w, eq, mn, big, k, x0=.25, up=.1):      # z63.pick(how="both") with the caps of a level of risk (k: 1 at Normal); a short's smallest order may be a tenth of the account at every level
    t = w * eq; a = np.abs(t); lim = np.where((w > 0) | big, .25 * k, np.maximum(.05 * k, np.minimum(up, mn / eq))) * eq; out = np.where(a >= mn, t, 0.)
    for s in (1, -1):
        j = np.where((np.sign(t) == s) & (a < mn) & (a >= x0 * mn) & (mn <= lim * 1.001))[0]; j = j[np.argsort(-a[j])]; left = a[(np.sign(t) == s) & (a < mn)].sum()
        for i in j:
            if left < mn[i] * .5: break
            out[i] = s * mn[i]; left -= mn[i]
    gap = t.sum() - out.sum(); s = np.sign(gap); j = np.where((np.sign(t) == s) & (out == 0) & (mn <= lim * 1.001))[0]
    for i in j[np.argsort(-a[j])]:
        if abs(gap) < .5 * mn[i] or a[i] < .05 * mn[i]: break
        out[i] = s * mn[i]; gap -= s * mn[i]
    s = -np.sign(gap); j = np.where((np.sign(out) == s) & (np.abs(out) <= mn * 1.001))[0]
    for i in j[np.argsort(a[j])]:
        if abs(gap) < .5 * mn[i]: break
        gap += out[i]; out[i] = 0.
    return out
def small(X, W, k, money, a, b, band=.2):      # an account that stays at so much money, hour by hour, with limit orders' costs: its returns, and what it held (as shares of it)
    G = X["G"]; cb, cs = X["P"]["limit"]; t4 = np.where((G["t"] >= a) & (G["t"] < b))[0]; N = W.shape[1]; lot = np.zeros(N); lot[G["btc"]], lot[G["eth"]] = .001, .01; q = np.zeros(N); out = []; P = np.zeros((len(t4), N), np.float32)
    for n, t in enumerate(t4):
        p, mn = Q.orders(G, t, lot); w = np.where(np.isfinite(G["pf"][t]), np.nan_to_num(W[t]), 0.); g = pick(w, money, mn, lot > 0, k); d = g - q; go = np.where(g == 0, q != 0, np.where((q == 0) | (np.sign(q) != np.sign(g)), True, (np.abs(d) >= mn) & (np.abs(d) > band * np.abs(g))))
        new = np.where(go, np.where(lot > 0, np.sign(g) * np.floor(np.abs(g) / np.maximum(lot * p, 1e-9) + 1e-6) * lot * p, g), q); e = new - q; c = np.where(e > 0, e * cb[t], -e * cs[t]).sum()
        pnl = (new * (G["r"][t] - G["pay"][t])).sum() - c; out.append(pnl / money); P[n] = new / money; q = new * (1 + G["r"][t]) * (money / max(money + pnl, 1.))
    return pd.Series(out, G["t"][t4]), P, t4
def load(part):      # the forecasts of the search's tests; since 2025 as the app has them: one set of models, learning
    X = Q.Z.load(part); p = Q.Z.forecast(X, Q.T.FROZEN["mix"])
    if part == 3: import rounds.a19 as A19, rounds.a22 as A22; X["B"] = "2026-12-01"; p = A19.forecast(X, A19.AGES[1], A22.APP, False, p)
    return X, p
def book(X, p, k): return np.nan_to_num(Q.Y.trade(X, p, **{**Q.T.FROZEN["set"], "target": .4 * k, "mg": 5 * k, "wide": .25 * k, "short": .05 * k})).astype(np.float32)
def day(a):      # minutes of one coin's day: open, high, low, close
    s, d = a; u = f"https://data.binance.vision/data/futures/um/daily/klines/{s}/1m/{s}-1m-{d}.zip"
    for n in range(3):
        try: b = urllib.request.urlopen(u, timeout=20).read(); break
        except Exception as e:
            if "404" in str(e) or n == 2: return a, None
            time.sleep(1 + n)
    z = zipfile.ZipFile(io.BytesIO(b)); o = np.full((1440, 4), np.nan)
    for r in z.read(z.namelist()[0]).decode().splitlines():
        c = r.split(",")
        if c[0].isdigit(): o[int(c[0]) // 60000 % 1440] = [float(v) for v in c[1:5]]
    return a, o
if __name__ == "__main__":
    os.makedirs(D, exist_ok=True)
    if ARGS == ["minutes"]:
        jobs = sorted({(s, d[:10]) for k in HOURS for d, x in pickle.load(open(D + f"held_{k}.pkl", "rb")).items() for s in x.coin})
        with ThreadPoolExecutor(16) as P: out = dict(P.map(day, jobs))
        pickle.dump(out, open(D + "minutes.pkl", "wb")); print(len(jobs), "days of a coin,", sum(v is None for v in out.values()), "missing")
    else:
        k = int(os.environ["PART"]); X, p = load(k); G = X["G"]; h, P, t4 = small(X, book(X, p, K["Max"]), K["Max"], 200., X["A"], X["B"]); out = {}
        for d in HOURS[k]:
            n = int(np.where(h.index == pd.Timestamp(d))[0][0]); i = np.where(P[n] != 0)[0]; out[d] = pd.DataFrame({"coin": [str(G["syms"][j]) for j in i], "q": P[n][i], "p": G["pf"][t4[n]][i]})
        pickle.dump(out, open(D + f"held_{k}.pkl", "wb")); print({d: (len(x), round(float(x.q[x.q > 0].sum()), 2), round(float(x.q[x.q < 0].sum()), 2)) for d, x in out.items()})
