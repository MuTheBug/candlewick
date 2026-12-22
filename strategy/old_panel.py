"""Daily and hourly panels of the years before perps (Binance spot, in dollars), in the layout of panel.npz, so the same code runs on them with DATA=data/old<OFF>.
Days end at OFF:00 UTC. A coin's price is its USDT pair's, or its BTC pair's times BTC's where there is no USDT pair (from 100 satoshi up). Turnover and trades: both pairs together.
usage: old_panel.py OFF"""
import glob, os, re, sys, numpy as np, pandas as pd
D0 = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data"); H = 3600_000
STABLE = set("TUSD PAX USDC USDS USDSB BUSD DAI EUR GBP AUD USDT WBTC BTCB BGBP PAXG RUB TRY NGN IDRT BKRW ZAR UAH BIDR USDP".split())
def base(p): return re.sub(r"(USDT|BTC)$", "", p)
def leveraged(b): return bool(re.fullmatch(r"(BULL|BEAR|.*(BULL|BEAR))|(BTC|ETH|ADA|LINK|BNB|XTZ|TRX|XRP|DOT|EOS|LTC|UNI|SXP|FIL|YFI|BCH|AAVE|SUSHI|XLM|1INCH)(UP|DOWN)", b))
def build(off):
    t0 = pd.Timestamp("2017-08-18") + pd.Timedelta(hours=off); ND = (pd.Timestamp("2020-09-01") - pd.Timestamp("2017-08-18")).days - 1; NH = ND * 24; T0 = t0.value // 10 ** 6; F = ("c", "h", "l", "qv", "tbqv", "n")
    pairs = {os.path.basename(p)[:-8] for p in glob.glob(f"{D0}/old_spot/*.parquet")}; B = sorted({base(p) for p in pairs}); drop = [b for b in B if b in STABLE or leveraged(b)]; B = [b for b in B if b not in drop]
    def rd(p):
        k = pd.read_parquet(f"{D0}/old_spot/{p}.parquet"); k = k[(k.qv > 0)]; i = ((k.t.values - T0) // H).astype(int); m = (i >= 0) & (i < NH); a = {f: np.full(NH, np.nan) for f in F}
        for f in F: a[f][i[m]] = k[f].values[m].astype(float)
        return a
    btc = rd("BTCUSDT"); bc = pd.Series(btc["c"]).ffill().values; X = {f: np.full((NH, len(B)), np.nan, np.float32) for f in F}
    for j, b in enumerate(B):
        u = rd(b + "USDT") if b + "USDT" in pairs else None; s = rd(b + "BTC") if b != "BTC" and b + "BTC" in pairs else None
        if s is not None:
            s["qv"] = s["qv"] * bc; s["tbqv"] = s["tbqv"] * bc; low = pd.Series(s["c"]).rolling(24 * 7, min_periods=1).median().values < 100e-8
            for f in ("c", "h", "l"): s[f] = np.where(low, np.nan, s[f] * bc)
        if u is not None and s is not None:
            first = np.argmax(np.isfinite(u["c"])) if np.isfinite(u["c"]).any() else NH; on = np.arange(NH) >= first          # the USDT pair from its first hour on
            a = {f: np.where(on, u[f], s[f]) for f in ("c", "h", "l")}; a.update({f: np.nansum([u[f], s[f]], 0) for f in ("qv", "tbqv", "n")})
        else: a = u if u is not None else s
        for f in F: X[f][:, j] = a[f]
    c = X["c"]; live = np.isfinite(c); out = f"{D0}/old{off}"; os.makedirs(out, exist_ok=True); halt = ~live[:, B.index("BTC")]; print("hours without any BTC trade:", int(halt.sum()), "days with fewer than 12 live hours:", [str((t0 + pd.Timedelta(days=int(d))).date()) for d in np.where((~halt).reshape(ND, 24).sum(1) < 12)[0]])
    ff = pd.DataFrame(c).ffill(limit=48).values; R = lambda a: a.reshape(ND, 24, -1); L = R(live).sum(1); ok = (L >= 12) | ((R(halt[:, None]).sum(1) > 0) & np.isfinite(R(ff)[:, -1]))      # the exchange itself was shut: keep the last price
    with np.errstate(all="ignore"):
        P = dict(close=np.where(ok, R(ff)[:, -1], np.nan), high=np.fmax.reduce(R(X["h"]), axis=1), low=np.fmin.reduce(R(X["l"]), axis=1), qv=np.nansum(R(X["qv"]), 1), tbqv=np.nansum(R(X["tbqv"]), 1), n=np.nansum(R(X["n"]), 1))
        P["high"] = np.fmax(P["high"], P["close"]); P["low"] = np.fmin(P["low"], P["close"]); f6 = np.log(pd.DataFrame(c).ffill(limit=6)).diff().values; P["rv"] = np.sqrt(np.nansum(R(f6) ** 2, 1)); P["ret_last4h"] = np.nansum(R(f6)[:, -4:], 1)
        ex = np.full((ND, len(B)), np.nan); ex[:-1] = c[24::24]; P["exec"] = ex; P["last"] = R(pd.DataFrame(c).ffill(limit=24).values)[:, -1]; P["fund"] = np.zeros_like(ex); P["fsig"] = np.full_like(ex, np.nan)
        c4 = pd.DataFrame(R(c).reshape(ND * 6, 4, -1).transpose(0, 2, 1).reshape(-1, 4)).ffill(axis=1).values[:, -1].reshape(ND * 6, -1); r4 = np.log(pd.DataFrame(c4)).diff().values.reshape(ND, 6, -1); rv4 = np.sqrt(np.nansum(r4 ** 2, 1))
    np.savez(f"{out}/panel.npz", syms=np.array([b + "USDT" for b in B]), dates=pd.date_range("2017-08-18", periods=ND).values, **{k: v.astype(np.float64) for k, v in P.items()}); np.savez(f"{out}/rv4.npz", rv4=rv4); np.save(f"{out}/h_c.npy", c); np.save(f"{out}/h_fund.npy", np.zeros_like(c)); return P, B, drop, pd.date_range("2017-08-18", periods=ND)
if __name__ == "__main__":
    off = int(sys.argv[1]); P, B, drop, d = build(off)
    if off == 0:
        print(len(B), "coins; left out:", " ".join(drop)); adv = pd.DataFrame(np.where(P["qv"] > 0, P["qv"], np.nan)).rolling(30, min_periods=5).median().values; age = np.cumsum(np.isfinite(P["close"]), 0); u = (np.nan_to_num(adv) >= 1e6) & (age >= 30) & np.isfinite(P["exec"]); s = pd.Series(u.sum(1), d)
        print("coins with $1M+ a day, 30+ days old, on the first of each month:", {str(k.date())[:7]: int(v) for k, v in s[s.index.day == 1].items()}); print(" ".join(B))
