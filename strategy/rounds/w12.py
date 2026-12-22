# eleventh search: trade forecasts of what a coin does beyond its peers. usage: w12.py [uni=wide] [way=simple,full] [kap=1.5] [s=.4] NAME+NAME ...
import sys, os, numpy as np
o = {a.split("=")[0]: a.split("=")[1] for a in sys.argv[1:] if "=" in a}; os.environ["UNI"] = o.get("uni", "")
import engine2 as E2, rounds.w3 as W3, rounds.w11 as W11
def ready(G, s=.4): M = E2.corrs(G, s=s, low=.08); return M, E2.own(M, G["U"])
def simple(G, p, sh, kap, **k): v = np.where(np.isfinite(G["vol"]), G["vol"], 1.) * np.where(np.isfinite(sh), sh, 1.); mu, U, _ = E2.neutral(G, p * v); return E2.build(G, mu, v, U, 4, kap, None, **k)      # every coin a bet of its own
def full(G, p, sh, M, kap, g=20., **k): U = np.isfinite(p) & G["U"] & np.isfinite(sh) & np.isfinite(G["pf"]); v = np.where(np.isfinite(G["vol"]), G["vol"], 1.); mu = E2.together(M, np.where(U, p / np.where(np.isfinite(sh), sh, 1.), 0.), U) * v; return E2.build(G, mu, v, U, 4, kap, M, g=g, **k)
if __name__ == "__main__":
    G = W3.setup(); M, sh = ready(G, float(o.get("s", .4))); print("share of a coin's movement beyond its peers:", np.nanmean(sh[G["U"]]).round(3), flush=True)
    for spec in [a for a in sys.argv[1:] if "=" not in a]:
        p = W11.blend(G, spec); print(f"{spec[:70]} | ranks 4, 12, 24, 48 h: {W11.quality(G, p)}", flush=True)
        for way in o.get("way", "simple,full").split(","):
            for kap in map(float, o.get("kap", "1.5").split(",")): W3.show(f"  {way} x{kap:g}", simple(G, p, sh, kap) if way == "simple" else full(G, p, sh, M, kap), 4, bool(int(o.get("half", 1))))
