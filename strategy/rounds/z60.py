# fifteenth search, for the app: its engine from its own window of 240 days (appengine3.py) against the tested one, at moments of 2025-26, with the models of the month. usage: UNI=all DATA=data/new END=2026-12-22 z60.py YYYY-MM-DDTHH:00 ...
import os, sys, time, pickle; os.environ.setdefault("UNI", "all")
import numpy as np, pandas as pd, tails as TL, relearn as RL, second_fit as SF, rounds.w4 as W4, rounds.z10 as Z10, rounds.z43 as Z43, appengine3 as A
END, TREES, NETS = Z10.END, (("qm_y8", 8), ("qn_y8", 8), ("qm_y12", 12), ("qn_y12", 12)), ("qmplace_net0", "qmplace_net1", "qm24place_net2", "qm24place_net3")
def sees(z, X, hi):      # what a network sees: readings that are the same for all coins of an hour in their usual shape, the others as places among the coins of the hour
    same = z["same"]; _, c = np.unique(hi, return_index=True); return np.hstack([SF.bell(X[:, same], z["knots"]), Z43.places(X[:, ~same].astype(np.float32), np.r_[c, len(hi)])]).astype(np.float32)
def net(z, Q, hi):      # all ten outputs of one network (second_fit.net), in plain numpy
    silu = lambda x: x / (1 + np.exp(-x)); _, g, c = np.unique(hi, return_inverse=True, return_counts=True); h = silu(Q @ z["a"] + z["ab"]); m = np.zeros((len(c), h.shape[1]), np.float32); np.add.at(m, g, h); return (silu(np.hstack([h, (m / c[:, None].astype(np.float32))[g]]) @ z["b"] + z["bb"]) @ z["c"] + z["cb"]) * z["sd"]
def forecast(X, hi, month):      # the mix of the frozen candidate, from the models kept for that month
    import lightgbm as lgb
    f = lambda n, e: f"{Z10.KEEP(n)}_{month}.{e}"; T = np.mean([SF.daily(lgb.Booster(model_file=f(n, "txt")).predict(X, num_threads=2), h) for n, h in TREES], 0); J = lgb.Booster(model_file=f("qj_x24", "txt")).predict(X, num_threads=2); P = []; Q = None
    for n in NETS: z = dict(np.load(f(n, "npz"))); Q = sees(z, X, hi) if Q is None or (z["knots"] != K).any() else Q; K = z["knots"]; o = net(z, Q, hi); P.append(np.mean([SF.daily(o[:, SF.HS.index(h)], h) for h in (8, 12, 24)], 0))
    return .5 * T + .5 * np.mean(P, 0) + J
def data(): G = TL.load(END, *TL.UNIS["all"]); return G, RL.premium(G), W4.crowd_data(G)
if __name__ == "__main__":
    t0 = time.time(); S = os.environ["PORT"]; tested = np.load(f"{S}/port_tested.npz", allow_pickle=True); at = {s: i for i, s in enumerate(tested["syms"])}; more = lambda x, v: np.hstack([x, np.full((len(x), 1), v, x.dtype)]); lo, tp, tw, tb = int(tested["t0"]), more(tested["p"], np.nan), more(tested["W"], 0), more(tested["bk"], 0);      # one column more: coins that were not there any more in the time tested
    D = data(); say = lambda *a: print(*a, round(time.time() - t0), "s", flush=True); say("data")
    for w in sys.argv[1:]:
        i = int((pd.Timestamp(w) - TL.T0).total_seconds() // 3600) - 1; W = A.window(*D, i); j = np.array([at.get(s, len(at)) for s in W["syms"]]); a = W["first"] - lo; rows = np.arange(24 * (W["n"] // 24 - A.BACK) - 1, W["n"]); full = np.full(W["c"].shape, np.nan)
        for c in np.array_split(rows, max(1, len(rows) // 360)):
            X, names, hi, ci = A.readings(W, c); month = pd.DatetimeIndex(W["t"][hi]).strftime("%Y-%m-01").values
            for m in np.unique(month): k = month == m; full[hi[k], ci[k]] = forecast(X[k], hi[k], m)
            say("  readings and forecasts", len(c), "hours", X.shape)
        old = tp[a + rows][:, j]; new = full[rows]; k = np.isfinite(old) & np.isfinite(new); e = lambda k: f"alike {np.corrcoef(old[k], new[k])[0, 1]:.4f}, slope {(old[k] * new[k]).sum() / (old[k] ** 2).sum():.3f}, only one has {(np.isfinite(old) != np.isfinite(new)).mean():.4f}"; last = np.zeros(k.shape, bool); last[-1] = True; say("forecasts of all hours:", e(k), "| of the last:", e(k & last))
        B = np.vstack([np.zeros((max(0, -a), len(j))), tb[max(0, a):a + W["n"]][:, j]]); tq = np.full(W["c"].shape, np.nan); tq[rows] = old; y = tw[a + W["n"] - 1][j]
        for n, p in (("tested forecasts", tq), ("the app's", full)): d = A.decide(W, p, B); x = d["weights"]; say(f"{w} {n}: weights differ by {np.abs(x - y).sum() / np.abs(y).sum():.3f} of the positions, alike {np.corrcoef(x, y)[0, 1]:.4f}, gross {np.abs(x).sum():.2f} tested {np.abs(y).sum():.2f}, risk {d['risk']:.3f} tested {tested['K'][a + W['n'] - 1, 2]:.3f}")
        pickle.dump(dict(W=W, p=full, book=B, weights=x, d={k: v for k, v in d.items() if k not in ("side", "M")}), open(f"{S}/port_run_{w.replace(':', '')}.pkl", "wb"), protocol=5)
