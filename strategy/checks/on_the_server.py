#!/usr/bin/env python3
"""What cannot be checked where the strategy was tested, because Bybit does not answer there: run this on your own server.
It reads public market data from Bybit (no key, no order, nothing of your account) and says
  1. what 2026 would have made with Bybit's own prices, funding and coins, beside what the test made with Binance's
  2. how much is traded in these coins on Bybit, against what the test takes for granted
  3. each coin's smallest order and highest leverage, and what they mean for an account of $200
Usage:  python3 strategy/checks/on_the_server.py          about half an hour; the result also goes to candlewick-check.txt
The positions are those of version 0.30.0's test with $200 (checks/orders_2026.py made the file beside this one)."""
import json, lzma, os, struct, sys, time, urllib.error, urllib.parse, urllib.request
from concurrent.futures import ThreadPoolExecutor
from threading import Lock

HERE = os.path.dirname(os.path.abspath(__file__))
API = os.environ.get("CANDLEWICK_BYBIT", "https://api.bybit.com")
PACE = float(os.environ.get("CANDLEWICK_PACE", "0.12"))  # seconds between two requests: far below what Bybit allows, the bot beside it does not notice
LEAST = 1.5e6  # the bot takes no coin that trades less than this a day
_gate, _next = Lock(), [0.0]


def ask(path, **q):
    url = f"{API}/v5/market/{path}?{urllib.parse.urlencode(q)}"
    for n in range(6):
        with _gate:
            now = time.time()
            wait = _next[0] - now
            _next[0] = max(now, _next[0]) + PACE
        if wait > 0:
            time.sleep(wait)
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": "candlewick-check"}), timeout=20) as r:
                a = json.load(r)
        except urllib.error.HTTPError as e:
            if e.code == 403:
                raise RuntimeError("Bybit refuses this address (HTTP 403). Run this on the server that trades.")
            a = {"retCode": e.code}
        except (OSError, ValueError):
            a = {"retCode": -1}
        if a.get("retCode") == 0:
            return a["result"]
        if a.get("retCode") == 10001:  # no such contract
            return None
        time.sleep(1.5 * (n + 1))
    raise RuntimeError(f"Bybit does not answer ({path}, code {a.get('retCode')}). Try again later.")


def instruments():
    out, cursor = {}, ""
    while True:
        r = ask("instruments-info", category="linear", limit=1000, **({"cursor": cursor} if cursor else {}))
        for x in r["list"]:
            if x.get("contractType") == "LinearPerpetual" and x.get("quoteCoin") == "USDT":
                out[x["symbol"]] = x
        cursor = r.get("nextPageCursor") or ""
        if not cursor:
            return out


def candles(symbol, t0, n):
    """The prices at n + 1 full hours from t0 on (None: no trade in the hour before), and what was traded in the hour before each."""
    close, turn, start, end = [None] * (n + 1), [0.0] * (n + 1), t0 - 3600, t0 + n * 3600
    while end > start:
        r = ask("kline", category="linear", symbol=symbol, interval=60, start=start * 1000, end=end * 1000 - 1, limit=1000)
        rows = r["list"] if r else []
        for x in rows:
            i = (int(x[0]) // 1000 - t0) // 3600 + 1  # a candle ends an hour after its start
            if 0 <= i <= n:
                close[i], turn[i] = float(x[4]), float(x[6])
        first = min((int(x[0]) // 1000 for x in rows), default=start)
        if len(rows) < 1000 or first <= start:
            break
        end = first
    return close, turn


def funding(symbol, t0, n):
    """What was paid at each of the n + 1 full hours."""
    paid, end = [0.0] * (n + 1), t0 + n * 3600
    while end >= t0:
        r = ask("funding/history", category="linear", symbol=symbol, startTime=t0 * 1000, endTime=end * 1000, limit=200)
        rows = r["list"] if r else []
        for x in rows:
            i = round((int(x["fundingRateTimestamp"]) / 1000 - t0) / 3600)
            if 0 <= i <= n:
                paid[i] += float(x["fundingRate"])
        first = min((int(x["fundingRateTimestamp"]) // 1000 for x in rows), default=t0)
        if len(rows) < 200 or first <= t0:
            break
        end = first - 1
    return paid


def earn(orders, close, paid, n):
    """What a coin's positions made between each full hour and the next, as a share of the money, and what it held.
    orders: (full hour, position from then on, its cost, 1: filled before the hour's funding) in the order of time; until the next order a
    position moves with the price. None: no price while it held something."""
    at, size, cost, early = orders
    out, held, pos, k = [0.0] * n, [0.0] * n, 0.0, 0
    for t in range(n):
        x, there = 0.0, pos
        if k < len(at) and at[k] == t:
            pos, x = size[k] / 2e4, -cost[k] / 1e6
            if early[k]:
                there = pos
            k += 1
        x -= there * paid[t]
        held[t] = pos
        if pos:
            a, b = close[t], close[t + 1]
            if a is None or b is None:
                out[t] = None
                continue
            r = b / a - 1
            x += pos * r
            pos *= 1 + r
        out[t] = x
    return out, held


def write(path, head, body):
    raw = json.dumps(head, separators=(",", ":")).encode()
    with open(path, "wb") as f:
        f.write(lzma.compress(struct.pack("<I", len(raw)) + raw + body, preset=9 | lzma.PRESET_EXTREME))


def read(path):
    """-> head, {level: {coin: orders}}, {level: {coin: what it made on each day with Binance's prices}}"""
    raw = lzma.open(path).read()
    k = struct.unpack("<I", raw[:4])[0]
    head, at, books, days = json.loads(raw[4 : 4 + k]), 4 + k, {}, {}
    for level in head["levels"]:
        books[level], days[level] = {}, {}
        for coin, c in head["orders"][level].items():
            o = []
            for kind, size in (("H", 2), ("h", 2), ("h", 2), ("b", 1)):
                o.append(struct.unpack_from(f"<{c}{kind}", raw, at))
                at += c * size
            books[level][coin] = o
            days[level][coin] = [x / 1e6 for x in struct.unpack_from(f"<{head['days']}i", raw, at)]
            at += head["days"] * 4
    return head, books, days


def middle(x):
    x = sorted(x)
    return x[len(x) // 2] if x else 0.0


def usual(turn, n):
    """The usual turnover a day over the last 30 days (their median, five days with trades at least) at the start of each day. None: not known yet."""
    day = [sum(turn[d * 24 + 1 : d * 24 + 25]) for d in range(n // 24)]
    out = []
    for d in range(n // 24):
        x = [v for v in day[max(0, d - 30) : d] if v > 0]
        out.append(None if d < 5 else middle(x) if len(x) >= 5 else 0.0)
    return out


def allowed(close, usually):
    """On which days the bot may trade a coin there, by its own rules: two weeks on the list, and enough turnover."""
    first = next(i for i, x in enumerate(close) if x is not None)
    since = first // 24 + 14 if first > 24 else 0
    return [d >= since and (u is None or u >= LEAST) for d, u in enumerate(usually)]


def month(days, a, b):
    m = 1.0
    for x in days[a:b]:
        m *= max(1 + x, 1e-9)
    return m ** (30.4 / max(b - a, 1)) - 1


def main():
    t1 = time.time()
    head, books, binance = read(os.path.join(HERE, "orders_2026.xz"))
    t0, days, n = head["start"], head["days"], head["days"] * 24
    say = []

    def tell(s=""):
        print(s, flush=True)
        say.append(s)

    listed = instruments()
    weight = {}
    for level in head["levels"]:
        for coin, o in books[level].items():
            weight[coin] = weight.get(coin, 0.0) + sum(abs(x) for x in o[1])
    coins = sorted(weight, key=lambda c: -weight[c])
    name = {c: head["names"].get(c) for c in coins}
    print(f"{len(coins)} coins to look at, about {len(coins) * 3 // 60 + 1} minutes ...", flush=True)
    done = [0]

    def fetch(c):
        got = None
        if name[c]:
            close, turn = candles(name[c], t0, n)
            if any(x is not None for x in close):
                got = close, turn, funding(name[c], t0, n)
        done[0] += 1
        if done[0] % 25 == 0:
            print(f"  {done[0]} of {len(coins)}, {time.time() - t1:.0f} s", flush=True)
        return c, got

    test, same, real, able = ({l: [0.0] * days for l in head["levels"]} for _ in range(4))
    need = {l: [0.0] * n for l in head["levels"]}
    amount = {l: [0.0, 0.0, 0.0] for l in head["levels"]}  # held in all, where Bybit has prices, where the bot may trade there
    ratio, gap = [], {l: [] for l in head["levels"]}
    with ThreadPoolExecutor(3) as pool:
        for c, got in pool.map(fetch, coins):
            most = float(listed[name[c]]["leverageFilter"]["maxLeverage"]) if name[c] in listed else 0.0
            usually = usual(got[1], n) if got else [None] * days
            may = allowed(got[0], usually) if got else [False] * days
            for m, was in enumerate(head["turnover"].get(c, [])):
                now = usually[min(m * 30 + 15, days - 1)]
                if now and was:
                    ratio.append(now / (was * 1e4))
            for level in head["levels"]:
                if c not in books[level]:
                    continue
                before = binance[level][c]
                x, held = earn(books[level][c], got[0], got[2], n) if got else ([None] * n, earn(books[level][c], [1.0] * (n + 1), [0.0] * (n + 1), n)[1])
                of = min(most, head["leverage"][level]) if most else head["leverage"][level]
                off = 0.0
                for d in range(days):
                    test[level][d] += before[d]
                    h = held[d * 24 : d * 24 + 24]
                    size = sum(map(abs, h))
                    amount[level][0] += size
                    for t in range(24):
                        need[level][d * 24 + t] += abs(h[t]) / of
                    part = x[d * 24 : d * 24 + 24]
                    if None in part:
                        continue
                    day = sum(part)
                    same[level][d] += before[d]
                    real[level][d] += day
                    off += day - before[d]
                    amount[level][1] += size
                    if may[d]:
                        able[level][d] += day
                        amount[level][2] += size
                gap[level].append((off, c))

    june = head["june"]
    tell(f"The test's positions of 2026 (to {time.strftime('%d %B', time.gmtime(t0 + n * 3600 - 1))}) on Bybit's own prices and funding; $200; a month | since June")
    gone = [c for c in coins if not name[c]]
    tell(f"{len(coins)} coins, {len(gone)} of them never on Bybit, {sum(1 for c in coins if name[c] and name[c] not in listed)} no longer there today")
    for level in head["levels"]:
        a, b, e = amount[level]
        tell(f"{level}:")
        for what, x, of in (("with Binance's prices, all coins", test, 1.0), ("the same, only where Bybit has prices", same, b / a), ("with Bybit's prices and funding", real, b / a), ("and only when the bot may trade them there", able, e / a)):
            tell(f"  {what:42s} {month(x[level], 0, days):+7.1%} | {month(x[level], june, days):+7.1%}   ({of:.0%} of what it held)")
        g = sorted(gap[level])
        tell("  most lost against Binance: " + ", ".join(f"{c.replace('USDT', '')} {v:+.1%}" for v, c in g[:4]) + "; most won: " + ", ".join(f"{c.replace('USDT', '')} {v:+.1%}" for v, c in g[-4:][::-1]))
    ratio.sort()
    if ratio:
        tell(f"Traded a day on Bybit against what the test took for granted (35% of Binance's): usually {middle(ratio):.2f} times, a quarter of the coins under {ratio[len(ratio) // 4]:.2f}")
    price = {x["symbol"]: float(x["lastPrice"] or 0) for x in ask("tickers", category="linear")["list"]}
    now = [name[c] for c in head["now"] if name.get(c) in listed]
    small, levs = [], []
    for s in now:
        f = listed[s]["lotSizeFilter"]
        small.append((max(float(f.get("minNotionalValue") or 5), float(f["minOrderQty"]) * price.get(s, 0)), s))
        levs.append(float(listed[s]["leverageFilter"]["maxLeverage"]))
    if now:
        dear = sorted((x for x in small if x[0] > 5.5), reverse=True)
        tell(f"The {len(now)} coins it held in the last weeks: smallest order over $5.50 for {len(dear)}" + (" (" + ", ".join(f"{s.replace('USDT', '')} ${v:.0f}" for v, s in dear[:8]) + ")" if dear else "") + f"; $200 holds {int(200 * 5 // 5.0)} smallest orders at 5x, {int(200 * 10 // 5.0)} at 10x")
        tell("  highest leverage: " + ", ".join(f"{sum(1 for x in levs if a <= x < b)} coins {w}" for a, b, w in ((0, 5, "under 5x"), (5, 10, "5x to under 10x"), (10, 20, "10x to under 20x"), (20, 25, "20x to under 25x"), (25, 1e9, "25x and more")) if any(a <= x < b for x in levs)))
    for level in head["levels"]:
        x = sorted(need[level])
        tell(f"Money tied up as margin at {level} ({head['leverage'][level]}x, or what the coin allows): usually {middle(x):.0%}, at most {x[-1]:.0%}, over 90% in {sum(1 for v in x if v > .9) / n:.1%} of the hours")
    print(f"({time.time() - t1:.0f} s)")
    with open("candlewick-check.txt", "w") as f:
        f.write("\n".join(say) + "\n")


if __name__ == "__main__":
    try:
        main()
    except RuntimeError as e:
        sys.exit(str(e))
