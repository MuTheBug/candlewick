# eighth search: the one test of exchange flows (2020-07..2026-05-23), then, for information only, dilution on 2025-01..2026-05-23
import numpy as np, pandas as pd, old as O, newdata2 as N, engine as E, loop as K, trades as Tr
from rounds.t5 import vt, F, luck, sim
END = "2026-05-24"
if __name__ == "__main__":
    O.init(np.load(f"{E.D}/bybit_w0.npz")["W0"]); m = vt(O.D.W0, .2); b, b2 = sim(O.fin(O.D.W0)), sim(O.fin(O.D.W0), 2.); X = N.scores(["dilution"])
    for nm, w, sp in (("exchange flows (test)", N.timing("exchange flows"), (("2020-07-01", END), ("2020-07-01", "2025-01-01"), ("2025-01-01", END))), ("dilution (information only)", N.sleeve("dilution", X["dilution"]), (("2025-01-01", END), ("2025-01-01", "2026-01-01"), ("2026-01-01", END)))):
        s = vt(np.nan_to_num(w), .2); print("==", nm, "| periods:", ", ".join(f"{a}..{z}" for a, z in sp)); O.line("the app's book", b, sp); x = sim(F(s)); O.line("alone (40% volatility)", x, sp); O.line("alone, 2x costs", sim(F(s), 2.), sp); K.save(f"{nm.split(' (')[0]}, alone (8th)", x); print("     correlation with the book", round(float(np.corrcoef(O.held(x)[sp[0][0]:sp[0][1]], O.held(b)[sp[0][0]:sp[0][1]])[0, 1]), 2))
        for q, t in ((.25, "book + a quarter"), (.125, "  an eighth"), (.5, "  a half")): W = F((1 - q) * m + q * s); y = sim(W); K.save(f"{nm.split(' (')[0]}, {t.strip()}", y); O.line(t, y, sp); O.line("     at 2x costs", sim(W, 2.), sp); g, p = luck(y, b, sp[0][0], END); print(f"     gain in Sharpe at equal volatility {g:+.2f}, luck p {p:.3f}")
    K.check(b); print("in all", len(K.stored()) - 1, "variants stored")
