#!/usr/bin/env python3
"""Which coins trade enough on Bybit for the bot, on every day since January 2025: run this on your own server, where Bybit answers.
It asks Bybit's public market data one question per coin (no key, no order, nothing of your account) and takes about 80 seconds.
It prints, packed into some lines of text that checks/real_turnover.py reads: for every coin and day, whether the usual day of the
last 30 (the median, as the bot reads it) is $1.5M or more; and that usual day itself at the first of every month, in steps of a quarter.
Usage:  python3 strategy/checks/turnover_on_the_server.py"""
import base64, datetime, hashlib, json, math, os, sys, time, urllib.parse, urllib.request, zlib
from concurrent.futures import ThreadPoolExecutor
from threading import Lock

HERE = os.path.dirname(os.path.abspath(__file__))
API = os.environ.get("CANDLEWICK_BYBIT", "https://api.bybit.com")
PACE = float(os.environ.get("CANDLEWICK_PACE", "0.12"))  # seconds between two questions: far below what Bybit allows
DAY, LEAST, STEP = 86400, 1.5e6, 1.25
FIRST, FROM, TO = (2024, 12, 1), (2025, 1, 1), (2026, 12, 22)
_gate, _next = Lock(), [0.0]


def second(day):
    return int(datetime.datetime(*day, tzinfo=datetime.timezone.utc).timestamp())


DAYS = (second(TO) - second(FROM)) // DAY
MONTHS = [d for d in range(DAYS) if datetime.datetime.fromtimestamp(second(FROM) + d * DAY, datetime.timezone.utc).day == 1]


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
        except (OSError, ValueError):
            a = {"retCode": -1}
        if a["retCode"] == 0:
            return a["result"]
        if a["retCode"] == 10001:  # a coin it does not know
            return None
        time.sleep(1.5 * (n + 1))
    raise RuntimeError(f"Bybit does not answer ({path}, code {a.get('retCode')}). Try again later.")


def usual(name):
    """For each day the median of the 30 days before it (0: fewer than five of them with trades)."""
    t0 = second(FIRST)
    r = ask("kline", category="linear", symbol=name, interval="D", start=t0 * 1000, end=second(TO) * 1000 - 1, limit=1000)
    day = {(int(x[0]) // 1000 - t0) // DAY: float(x[6]) for x in (r["list"] if r else [])}
    out, skip = [], (second(FROM) - t0) // DAY
    for e in range(skip, skip + DAYS):
        x = sorted(v for v in (day.get(d, 0.0) for d in range(e - 30, e)) if v > 0)
        out.append(0.0 if len(x) < 5 else (x[(len(x) - 1) // 2] + x[len(x) // 2]) / 2)
    return out


def pack(rows):
    """rows[coin][day] in dollars -> text. For every coin the days between its changes from under to over the floor and back (0: no more),
    then its steps of a quarter at the first of each month."""
    raw = bytearray()
    for r in rows:
        was, last = False, -1
        for d, v in enumerate(r):
            if (v >= LEAST) != was:
                gap, was, last = d - last, not was, d
                while gap > 127:
                    raw.append(128 | gap & 127)
                    gap >>= 7
                raw.append(gap)
        raw.append(0)
    code = [[0 if r[d] <= 0 else 1 + max(0, min(250, round(math.log(r[d] / 1e4) / math.log(STEP)))) for d in MONTHS] for r in rows]
    raw += bytes((c[k] - (c[k - 1] if k else 0)) % 256 for k in range(len(MONTHS)) for c in code)
    raw = bytes(raw)
    return base64.b64encode(zlib.compress(raw, 9)).decode(), hashlib.sha256(raw).hexdigest()[:16]


def unpack(text):
    """What was printed -> its first line, enough[coin][day], and the usual day [coin][month] in dollars."""
    head, *lines = [x.strip() for x in text.strip().splitlines()]
    h = dict(x.split("=") for x in head.split()[1:])
    raw = zlib.decompress(base64.b64decode("".join(lines)))
    assert hashlib.sha256(raw).hexdigest()[:16] == h["mark"], "damaged on the way"
    n, days, months, at, enough = int(h["coins"]), int(h["days"]), int(h["months"]), 0, []
    for _ in range(n):
        row, was, last = [False] * days, False, -1
        while True:
            gap = shift = 0
            while raw[at] & 128:
                gap |= (raw[at] & 127) << shift
                shift += 7
                at += 1
            gap |= raw[at] << shift
            at += 1
            if gap == 0:
                break
            new = last + gap
            if was:
                row[last:new] = [True] * (new - last)
            was, last = not was, new
        if was:
            row[last:] = [True] * (days - last)
        enough.append(row)
    code = [[0] * months for _ in range(n)]
    for k in range(months):
        for i in range(n):
            code[i][k] = (raw[at + k * n + i] + (code[i][k - 1] if k else 0)) % 256
    return h, enough, [[0.0 if c == 0 else 1e4 * STEP ** (c - 1) for c in r] for r in code]


def main():
    coins = json.load(open(os.path.join(HERE, "bybit_days.json")))
    names = [v["name"] if isinstance(v, dict) else None if v is None else c for c, v in coins.items()]
    with ThreadPoolExecutor(3) as pool:
        rows = list(pool.map(lambda n: usual(n) if n else [0.0] * DAYS, names))
    text, mark = pack(rows)
    print(f"turnover coins={len(rows)} from={FROM[0]}-{FROM[1]:02d}-{FROM[2]:02d} days={DAYS} months={len(MONTHS)} floor={LEAST:.0f} letters={len(text)} mark={mark}")
    for i in range(0, len(text), 160):
        print(text[i : i + 160])


if __name__ == "__main__":
    try:
        main()
    except RuntimeError as e:
        sys.exit(str(e))
