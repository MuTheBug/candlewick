"""Trading the second engine: one optimiser for the daily book and the engine's forecasts, 4-hourly, filled two minutes after the decision. Also the app as it is (0.23.0), with the same fills.
Every array is [hour, coin]; row t is known at the close of hour t, filled two minutes into the next."""
import os, numpy as np, pandas as pd, engine2 as E2
D = E2.D; NO = np.zeros((0, 1, 1), np.float32); STEP = 4; RISK = 20.
def grid(end): G = E2.grid(end); G["cost"] = G["cost"].astype(float); return G
def book(G, name="u8_w.npz", d=None):      # the app's daily targets at Normal: decided at 00:00, held until the next one
    z = np.load(f"{d or E2.D}/{name}", allow_pickle=True); W = z["W"]; ix = {s: i for i, s in enumerate(z["syms"])}; c = np.array([ix.get(s, -1) for s in G["syms"]]); W = np.where(c >= 0, W[:, c], 0.); k = ((G["t"] - E2.T0) // pd.Timedelta(days=1)).values - 1; return np.where((k >= 0)[:, None], W[np.clip(k, 0, len(W) - 1)], 0.)
def app(G, bk, p, kap=1.5):      # 0.23.0: engine and book apart, each at 40% volatility, half and half, 40% again
    mu, U, v = E2.neutral(G, p * G["vol"]); e = E2.sized(G, E2.raw(mu, v, G["cost"], G["r"], U, NO, 1, kap, RISK, STEP, 0, 1)); return E2.sized(G, .5 * bk + .5 * e), e
def second(G, bk, p, share=.5, kap=1.5, book_scale=True):      # trades only the coins of G's universe, whatever the forecasts cover; the book's wish becomes a forecast in the engine's own units; the cost is weighed against the engine's forecast
    mu, U, v = E2.neutral(G, np.where(G["U"], p, np.nan) * G["vol"]); wish = np.where(U, mu / (RISK * v ** 2), 0.); ke = E2.scale(G, wish); kb = E2.scale(G, bk) if book_scale else np.ones(len(bk)); want = np.where(ke[:, None] > 0, bk * (kb / np.maximum(ke, 1e-9))[:, None], 0.); ok = (U | (np.abs(want) > 0)) & np.isfinite(G["pf"]) & np.isfinite(G["vol"]); vv = np.where(np.isfinite(G["vol"]), G["vol"], 1.)
    return E2.build(G, (1 - share) * np.where(U, mu, 0.) + share * RISK * vv ** 2 * want, vv, ok, STEP, kap * (1 - share))
def daily(G, w, mult, a, b): s = E2.sim(G, w, mult, step=STEP); return E2.day(G, s["net"], a, b), s
