# the hedge guard (SAFEGUARDS.md): an exchange closes a part of the shorts by force, those with the largest gains first, in any minute of twelve crash hours (rounds/b1.py). What is left of the account at the end of the hour, when the longs are cut and how?
# usage: b2.py
import pickle, numpy as np, pandas as pd
D = "data/crash/"; M = pickle.load(open(D + "minutes.pkl", "rb")); E = {}
for k in (1, 2, 3): E.update(pickle.load(open(D + f"held_{k}.pkl", "rb")))
LEVELS = {"Max": 1., "Normal": .5, "Low": .25}; MM = .02; SLIP = .02      # positions against Max; the margin an exchange wants; what a cut in a crash costs
def event(d, x):      # moves since the decision, minute by minute, from the second minute of the hour on: closes and lows [minute, coin]
    a = pd.Timestamp(d).hour * 60 + 2; Z = np.stack([M[s, d[:10]] for s in x.coin], 1)[a:a + 60]; p = x.p.values.astype(float); c = pd.DataFrame(Z[:, :, 3]).ffill().bfill().values; l = np.where(np.isfinite(Z[:, :, 2]), Z[:, :, 2], c)
    return c / p - 1, l / p - 1, x.q.values.astype(float)
def take(order, value, amount):      # the share of each that makes up the amount, in that order
    s = np.zeros(len(value)); left = amount
    for i in order:
        if left <= 0: break
        s[i] = min(1., left / max(value[i], 1e-12)); left -= s[i] * value[i]
    return s
def run(c, l, q, m0, f, rule, wait):      # f of the shorts closed in minute m0, the longs cut `wait` minutes later; every long at its minute's low, every short at its close
    long = q > 0; v = np.abs(q) * (1 + c[m0]); short = np.where(q < 0)[0]; s = take(short[np.argsort(c[m0][short])], v, f * v[short].sum()); q1 = q * (1 - s); cash = 1 + (q * s) @ c[m0]; m = min(m0 + wait, len(c) - 1)
    def lives(qq, cash, a, b): return all(cash + np.maximum(qq, 0) @ l[i] + np.minimum(qq, 0) @ c[i] > MM * (np.abs(qq) * (1 + c[i])).sum() for i in range(a, b))
    if wait and not lives(q1, cash, m0 + 1, m + 1): return 0.
    if rule != "nothing":
        w = np.where(long, q1 * (1 + c[m]), 0.); gone = (np.abs(q) * s * (1 + c[m])).sum(); li = np.where(long)[0]; share = gone / (np.abs(q) * (1 + c[m]))[short].sum()
        k = np.where(long, share, 0.) if rule == "the same share of every long" else np.where(long, min(1., gone / max(w.sum(), 1e-12)), 0.) if rule == "as many USDT, of every long" else take(li[np.argsort(-w[li])], w, gone)
        sold = q1 * k * (1 + c[m]); cash += (q1 * k) @ c[m] - SLIP * sold.sum(); q1 = q1 * (1 - k)
    return max(0., cash + q1 @ c[-1]) if lives(q1, cash, m + 1, len(c)) else 0.
if __name__ == "__main__":
    RULES = ("nothing", "the same share of every long", "as many USDT, of every long", "as many USDT, largest first"); EV = {d: event(d, x) for d, x in E.items()}
    print("what is left of 1.00: in the worst minute of all, on average of the twelve worst minutes, and the share of all minutes that end at zero")
    for wait in (0, 1, 2):
        for level in LEVELS:
            for f in (.1, .25, .5, 1.):
                R = {r: [np.array([run(c, l, q * LEVELS[level], m, f, r, wait) for m in range(0, len(c) - 2, 2)]) for c, l, q in EV.values()] for r in RULES}
                print(f"{wait} min later, {level:6s} {f:4.0%} of the shorts closed | " + "; ".join(f"{r}: {min(v.min() for v in x):.2f} {np.mean([v.min() for v in x]):.2f} {np.mean(np.concatenate(x) == 0):.1%}" for r, x in R.items()), flush=True)
    print("\nnothing forced, at Max: the lowest minute of the hour, and the lowest level it stayed at or under for 5 minutes in a row")
    for d, (c, l, q) in EV.items(): e = pd.Series(1 + c @ q); print(f"  {d}  {e.min():.2f}  {e.rolling(5).max().min():.2f}")
