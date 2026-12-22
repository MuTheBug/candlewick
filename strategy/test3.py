"""The third search's one test: 2025-01..2026-11, the frozen version and the frozen candidate."""
import numpy as np, overlay as O, dev3 as D, engine as E
SP = (("2025-01-01", "2026-12-01"), ("2025-01-01", "2026-01-01"), ("2026-01-01", "2026-12-01"))
if __name__ == "__main__":
    O.init(None, "2024-12-20"); W = D.fin(D.W0, .34); d = O.G["P"]["dates"]; m = d >= "2025-01-01"; K = {}
    for tag, a in (("frozen", dict(cut=False)), ("candidate", dict(x=2., W=W))):
        for c in (1., 2.): q, n, g, tn = O.run(mult=c, **a); K[tag, c] = q; print(f"{tag:10s} {c:.0f}x costs", O.line(q, SP), f"| turnover {tn[m].mean():.2f} gross {g[m].mean():.2f}")
    for r in (1, 2, 3): print("control: random coins", O.line(O.run(x=2., W=W, rnd=r)[0], SP))
    y = (K["candidate", 1.] - K["frozen", 1.])[m][:-1]; g = np.random.default_rng(1); b = [np.concatenate([y[i:i + 20] for i in g.integers(0, len(y) - 20, len(y) // 20)]).mean() * 365 for _ in range(4000)]
    print("gain a year (sum of daily)", round(y.mean() * 365, 3), "90% range", np.round(np.quantile(b, [.05, .95]), 3))
