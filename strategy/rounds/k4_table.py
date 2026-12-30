# twenty-third search (PROTOCOL23.md, item 3): the dated notices of exchanges from two public tables, one line each -> data/notices.csv (group, ticker, time UTC in ms, exchange). Times only: no price of those tables is read.
# usage: python3 -I k4_table.py LISTINGS.csv (github.com/pianist161/crypto-exchange-listings) ARCHIVE.csv (github.com/ticklisting/crypto-exchange-listings) OUT.csv
import csv, sys, re, datetime as dt, collections
def ms(s): t = dt.datetime.fromisoformat(s.replace("Z", "+00:00")); t = t if t.tzinfo else t.replace(tzinfo=dt.timezone.utc); return int(t.timestamp() * 1000)
OTHER = {"bingx", "gate", "htx", "mexc", "okx", "kucoin", "kraken", "cryptocom", "robinhood"}
def one(ex, kind, market):      # the group of a notice, as in the protocol
    m = market.lower()
    if kind in ("delist", "delisting"): return {"binance": "delisting at Binance", "upbit": "delisting at Upbit or Bithumb", "bithumb": "delisting at Upbit or Bithumb", "bybit": "delisting at Bybit"}.get(ex)
    if kind in ("warning", "delisting-watch"): return {"binance": "warning at Binance", "upbit": "warning at Upbit or Bithumb", "bithumb": "warning at Upbit or Bithumb"}.get(ex)
    if kind in ("spot", "futures", "listing", "roadmap"):
        perp = kind == "futures" or m == "perp"
        if ex in ("upbit", "bithumb"): return None if perp or (ex == "upbit" and "btc" in m and "krw" not in m) else "listing in won"
        if ex == "binance": return "futures listing at Binance" if perp else "spot listing at Binance" if kind == "spot" or m == "spot" else None
        if ex == "bybit": return "futures listing at Bybit" if perp else "listing elsewhere"
        if ex == "coinbase": return None if perp else "listing at Coinbase"
        if ex in OTHER: return None if perp else "listing elsewhere"
    return None
if __name__ == "__main__":
    E = []; lost = collections.Counter()
    for r in csv.DictReader(open(sys.argv[1])):
        g = one(r["exchange"], r["kind"], r["market"])
        if g is None or not r["announced_at"]: lost["first table: " + ("no time" if g else f"{r['exchange']} {r['kind']} {r['market'][:12]}")] += 1; continue
        E.append((g, r["ticker"].strip().upper(), ms(r["announced_at"]), r["exchange"]))
    for r in csv.DictReader(open(sys.argv[2])):
        g = one(r["venue"], r["kind"], r["market"])
        if g is None or not r["announced_at"]: continue
        for t in re.split(r"[;,| ]+", r["tickers"]):
            if t: E.append((g, t.strip().upper(), ms(r["announced_at"]), r["venue"]))
    E = [e for e in E if re.fullmatch(r"[A-Z0-9]{1,20}", e[1])]; E.sort(key=lambda e: (e[0], e[1], e[2])); O = []
    for e in E:
        if O and O[-1][:2] == e[:2] and e[2] - O[-1][2] < 7 * 86400000: continue      # the same notice in the other table, or a reminder within a week
        O.append(e)
    csv.writer(open(sys.argv[3], "w")).writerows(O); c = collections.Counter((e[0], dt.datetime.fromtimestamp(e[2] / 1000, dt.timezone.utc).year) for e in O); Y = range(2019, 2027)
    print("notices by year", *Y); [print(f"{g:32s}", *(f"{c[g, y]:5d}" for y in Y)) for g in sorted({e[0] for e in O})]; print("left out:", lost.most_common(8))
