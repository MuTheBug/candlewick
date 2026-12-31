#!/usr/bin/env python3
"""How much is traded in each coin on Bybit, from January 2025 on: run this on your own server, where Bybit answers.
It asks Bybit's public market data one question per coin (no key, no order, nothing of your account) and takes about 80 seconds.
It prints the usual day of the last 30 (the median, as the bot reads it) at every tenth day, packed into some lines of text,
which checks/real_turnover.py reads.   Usage:  python3 strategy/checks/turnover_on_the_server.py"""
import base64, datetime, hashlib, json, math, os, sys, time, urllib.parse, urllib.request, zlib
from concurrent.futures import ThreadPoolExecutor
from threading import Lock

HERE = os.path.dirname(os.path.abspath(__file__))
API = os.environ.get("CANDLEWICK_BYBIT", "https://api.bybit.com")
PACE = float(os.environ.get("CANDLEWICK_PACE", "0.12"))  # seconds between two questions: far below what Bybit allows
DAY = 86400
FIRST, FROM, TO, EVERY = (2024, 11, 25), (2025, 1, 1), (2026, 12, 1), 10
STEPS = (1.08, 1.12, 1.16, 1.25, 1.4)  # how fine the numbers are: the first that keeps the text short enough
LONGEST = 26000
_gate, _next = Lock(), [0.0]


def second(day):
    return int(datetime.datetime(*day, tzinfo=datetime.timezone.utc).timestamp())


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
    """The median day of the 30 before each step (0: fewer than five days with trades)."""
    a, b, t0 = second(FROM), second(TO), second(FIRST)
    r = ask("kline", category="linear", symbol=name, interval="D", start=t0 * 1000, end=b * 1000 - 1, limit=1000)
    days = {(int(x[0]) // 1000 - t0) // DAY: float(x[6]) for x in (r["list"] if r else [])}
    out = []
    for t in range(a, b, EVERY * DAY):
        e = (t - t0) // DAY
        x = sorted(v for v in (days.get(d, 0.0) for d in range(e - 30, e)) if v > 0)
        out.append(0.0 if len(x) < 5 else (x[(len(x) - 1) // 2] + x[len(x) // 2]) / 2)
    return out


def pack(rows, step):
    code = [[0 if v <= 0 else 1 + max(0, min(250, round(math.log(v / 1e4) / math.log(step)))) for v in r] for r in rows]
    raw = bytes((r[k] - (r[k - 1] if k else 0)) % 256 for k in range(len(rows[0])) for r in code)
    return base64.b64encode(zlib.compress(raw, 9)).decode(), hashlib.sha256(raw).hexdigest()[:16]


def unpack(text):
    """The other way round: what was printed -> [coin][step] in dollars a day."""
    head, *lines = [x.strip() for x in text.strip().splitlines()]
    h = dict(x.split("=") for x in head.split()[1:])
    raw = zlib.decompress(base64.b64decode("".join(lines)))
    assert hashlib.sha256(raw).hexdigest()[:16] == h["mark"], "damaged on the way"
    n, k, step = int(h["coins"]), int(h["steps"]), float(h["by"])
    rows = [[0] * k for _ in range(n)]
    for j in range(k):
        for i in range(n):
            rows[i][j] = (raw[j * n + i] + (rows[i][j - 1] if j else 0)) % 256
    return h, [[0.0 if c == 0 else 1e4 * step ** (c - 1) for c in r] for r in rows]


def main():
    coins = json.load(open(os.path.join(HERE, "bybit_days.json")))
    names = [v["name"] if isinstance(v, dict) else None if v is None else c for c, v in coins.items()]
    steps = len(range(second(FROM), second(TO), EVERY * DAY))
    with ThreadPoolExecutor(3) as pool:
        rows = list(pool.map(lambda n: usual(n) if n else [0.0] * steps, names))
    for by in STEPS:
        text, mark = pack(rows, by)
        if len(text) <= LONGEST:
            break
    print(f"turnover coins={len(rows)} steps={steps} from={FROM[0]}-{FROM[1]:02d}-{FROM[2]:02d} every={EVERY} by={by} mark={mark}")
    for i in range(0, len(text), 160):
        print(text[i : i + 160])


if __name__ == "__main__":
    try:
        main()
    except RuntimeError as e:
        sys.exit(str(e))
