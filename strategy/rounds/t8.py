# eighth search, the one test of the two turned-around ideas on 2025-01..2026-11 (unseen for both). Each is added to the app's book at a quarter of the risk
import numpy as np, pandas as pd, old as O, engine as E, loop as K, trades as Tr
from rounds.t5 import vt, F, luck, sim
SP = (("2025-01-01", "2026-12-01"), ("2025-01-01", "2026-01-01"), ("2026-01-01", "2026-12-01"), ("2023-02-01", "2025-01-01"))
def half(x): h = O.held(x); return " ".join(f"{O.sr(h[a:b]):+.1f}" for a, b in (("2025-01-01", "2025-06-30"), ("2025-07-01", "2025-12-31"), ("2026-01-01", "2026-06-30"), ("2026-07-01", "2026-11-30")))
if __name__ == "__main__":
    import newdata as N
    O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); R, _ = N.sleeves(); m = vt(O.D.W0, .2); b, b2 = sim(O.fin(O.D.W0)), sim(O.fin(O.D.W0), 2.); print("2025-01..2026-11 (the test), 2025, 2026, and 2023-02..2024-12 (chosen on)"); O.line("the app's book", b, SP); O.line("the app's book, 2x costs", b2, SP)
    for nm, k in (("resting sellers", "book imbalance"), ("futures premium followed", "dated futures premium")):
        s = vt(-np.nan_to_num(R[k]), .2); x, x2 = sim(F(s)), sim(F(s), 2.); print("==", nm); O.line("alone (40% volatility)", x, SP); O.line("alone, 2x costs", x2, SP); print("     half-years in the test:", half(x), "| correlation with the book", round(float(np.corrcoef(O.held(x)["2025-01-01":"2026-11-30"], O.held(b)["2025-01-01":"2026-11-30"])[0, 1]), 2)); K.save(f"{nm}, alone (8th)", x)
        for q, t in ((.25, "book + a quarter (candidate)"), (.125, "  neighbour: an eighth"), (.5, "  neighbour: a half")):
            W = F((1 - q) * m + q * s); y, y2 = sim(W), sim(W, 2.); K.save(f"{nm}, {t.strip()}", y); O.line(t, y, SP); O.line("     at 2x costs", y2, SP); g, p = luck(y, b, "2025-01-01"); print(f"     same worst fall: {K.at(K.held(y), K.B, K.C):+.1%} a month against {K.at(K.held(b), K.B, K.C):+.1%} | gain in Sharpe at equal volatility {g:+.2f}, luck p {p:.3f}")
