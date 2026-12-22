"""The five finalists. usage: final_wick.py valid | test NAME"""
import sys, numpy as np, pandas as pd, wick as W, trades as Tr
F = dict(A=dict(ks=(12.,)), B=dict(ks=(8., 12., 18.)), C=dict(ks=(10., 14., 20.)), D=dict(ks=(12.,), v="max"), E=dict(ks=(8., 12., 18.), v="max")); BASE = dict(hold=4, thru=3e-3)
def init(end): W.init(end); W.G["mx"] = np.maximum(W.G["vol"], np.sqrt((pd.DataFrame(W.G["r"]) ** 2).rolling(24, min_periods=12).mean()).values).astype(np.float32)
def run(n, **k): a = {**BASE, **F[n], **k}; return W.run(**{**a, **({"v": W.G["mx"]} if "v" in a else {})})
def months(r, a, b): x = pd.Series(Tr.daily(r[0]), pd.date_range("2020-01-01", periods=len(r[0]) // 24))[a:b]; return " ".join(f"{v:+.0%}" for v in (1 + x).groupby(x.index.to_period("M")).prod() - 1)
if __name__ == "__main__":
    if sys.argv[1] == "valid": init("2025-01-01"); sp = (("2020-07-01", "2024-01-01"), ("2024-01-01", "2025-01-01")); names = "ABCDE"; a, b = "2024-01-01", "2024-12-31"
    else: init("2026-12-01"); sp = (("2025-01-01", "2026-01-01"), ("2026-01-01", "2026-12-01"), ("2025-01-01", "2026-12-01")); names = sys.argv[2]; a, b = "2025-01-01", "2026-11-30"
    for n in names:
        for tag, k in (("", {}), (" 2x costs", dict(mult=2.)), (" 1% through", dict(thru=.01)), (" no bounce", dict(late=True))): r = run(n, **k); W.line(n + tag, r, sp); (tag == "" and print("   months:", months(r, a, b)))
