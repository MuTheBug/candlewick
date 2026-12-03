"""Simulated Bybit public market API for the screenshot test (see build-host-engine.sh),
or for trying Candlewick where api.bybit.com cannot be reached. Prices are a
deterministic random walk with trends, ending near today's levels; volume
follows a daily cycle and rises with volatility. It also answers as a simulated
OpenAI-compatible AI at /v1/chat/completions (Settings > AI base URL
http://<host>:<port>/v1, any key) with canned replies, to test the AI screens.
Usage: python3 fake_bybit.py [port]"""
import json, math, random, time, hashlib
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
from urllib.parse import urlparse, parse_qs

SYMBOLS = {"BTCUSDT": (97000, 0.01, "0.001"), "ETHUSDT": (3600, 0.01, "0.01"), "SOLUSDT": (210, 0.001, "0.1"),
           "XRPUSDT": (2.4, 0.0001, "1"), "DOGEUSDT": (0.38, 0.00001, "1"), "BNBUSDT": (690, 0.01, "0.01"),
           "ADAUSDT": (1.05, 0.0001, "1"), "AVAXUSDT": (42, 0.001, "0.1"), "LINKUSDT": (24, 0.001, "0.1"),
           "SUIUSDT": (4.2, 0.0001, "1")}
IV = {"1": 60, "3": 180, "5": 300, "15": 900, "30": 1800, "60": 3600, "120": 7200, "240": 14400, "360": 21600,
      "720": 43200, "D": 86400, "W": 604800, "M": 2592000}
NBARS = 12000
cache = {}

def series(sym, iv):
    key = (sym, iv)
    if key in cache: return cache[key]
    p0, tick, _ = SYMBOLS[sym]
    rng = random.Random(int(hashlib.md5(f"{sym}{iv}".encode()).hexdigest()[:8], 16))
    now = int(time.time()) // iv * iv
    start = now - (NBARS - 1) * iv
    vol = 0.0055 * math.sqrt(iv / 3600)
    px = p0 * math.exp(-0.15)  # end near p0
    out, drift, regime = [], 0.0, 0
    base_turn = p0 * 40 * (iv / 3600) * (1 if sym == "BTCUSDT" else 0.3)
    for k in range(NBARS):
        t = start + k * iv
        if regime <= 0:
            drift = rng.gauss(0, vol * 0.25); regime = rng.randint(80, 400)
        regime -= 1
        r = drift + rng.gauss(0, vol)
        o = px; c = px * math.exp(r)
        h = max(o, c) * (1 + abs(rng.gauss(0, vol * 0.5))); l = min(o, c) * (1 - abs(rng.gauss(0, vol * 0.5)))
        hour = (t % 86400) / 3600
        cycle = 1 + 0.65 * math.sin(2 * math.pi * (hour - 9) / 24)
        turn = base_turn * cycle * math.exp(rng.gauss(0, 0.45)) * (1 + 18 * abs(r))
        out.append([t, o, h, l, c, turn / ((o + c) / 2), turn])
        px = c
    f = p0 / out[-1][4]  # the latest price ends near today's level
    out = [[b[0], b[1] * f, b[2] * f, b[3] * f, b[4] * f, b[6] / ((b[1] + b[4]) / 2 * f), b[6]] for b in out]
    cache[key] = out
    return out

def fmt(x, tick):
    d = max(0, -int(math.floor(math.log10(tick))))
    return f"{x:.{d}f}"

class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, result, code=0, msg="OK"):
        body = json.dumps({"retCode": code, "retMsg": msg, "result": result, "time": int(time.time() * 1000)}).encode()
        self.send_response(200); self.send_header("Content-Type", "application/json"); self.send_header("Content-Length", str(len(body)))
        self.end_headers(); self.wfile.write(body)
    def do_POST(self):
        u = urlparse(self.path)
        n = int(self.headers.get("Content-Length", "0"))
        body = json.loads(self.rfile.read(n) or b"{}")
        if u.path.endswith("/chat/completions"):
            out = json.dumps({"choices": [{"message": {"role": "assistant", "content": fake_ai_reply(body)}}],
                              "usage": {"prompt_tokens": 1000, "completion_tokens": 300}}).encode()
            self.send_response(200); self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(out))); self.end_headers(); self.wfile.write(out)
            return
        self.send({}, 10001, "unknown path")
    def do_GET(self):
        u = urlparse(self.path); q = {k: v[0] for k, v in parse_qs(u.query).items()}
        cat = q.get("category", "linear")
        if u.path == "/v5/market/time":
            return self.send({"timeSecond": str(int(time.time())), "timeNano": str(time.time_ns())})
        if u.path == "/v5/market/kline":
            sym = q.get("symbol", "BTCUSDT")
            if sym not in SYMBOLS: return self.send({"list": []})
            iv = IV.get(q.get("interval", "60"), 3600); lim = min(1000, int(q.get("limit", 200)))
            s = series(sym, iv); end = int(q.get("end", "0")) // 1000
            rows = [b for b in s if not end or b[0] <= end][-lim:]
            tick = SYMBOLS[sym][1]
            return self.send({"symbol": sym, "category": cat, "list": [[str(b[0] * 1000), fmt(b[1], tick), fmt(b[2], tick), fmt(b[3], tick),
                fmt(b[4], tick), f"{b[5]:.4f}", f"{b[6]:.2f}"] for b in reversed(rows)]})
        if u.path == "/v5/market/instruments-info":
            lst = []
            for s, (p, tick, step) in SYMBOLS.items():
                lst.append({"symbol": s, "status": "Trading", "baseCoin": s[:-4], "quoteCoin": "USDT", "symbolType": "",
                            "priceFilter": {"tickSize": str(tick)}, "lotSizeFilter": {"qtyStep": step, "minOrderQty": step,
                            "maxOrderQty": "1000000", "minNotionalValue": "5"}, "leverageFilter": {"maxLeverage": "50"}})
            return self.send({"category": cat, "list": lst, "nextPageCursor": ""})
        if u.path == "/v5/market/tickers":
            lst = []
            for s, (p, tick, step) in SYMBOLS.items():
                d = series(s, 3600); last = d[-1][4]; prev = d[-25][4]
                lst.append({"symbol": s, "lastPrice": fmt(last, tick), "markPrice": fmt(last, tick), "indexPrice": fmt(last, tick),
                            "price24hPcnt": f"{last / prev - 1:.4f}", "highPrice24h": fmt(max(b[2] for b in d[-24:]), tick),
                            "lowPrice24h": fmt(min(b[3] for b in d[-24:]), tick), "volume24h": f"{sum(b[5] for b in d[-24:]):.2f}",
                            "turnover24h": f"{sum(b[6] for b in d[-24:]):.2f}", "fundingRate": "0.0001", "openInterest": "1000",
                            "bid1Price": fmt(last - tick, tick), "ask1Price": fmt(last + tick, tick), "nextFundingTime": str((int(time.time()) // 28800 + 1) * 28800000)})
            return self.send({"category": cat, "list": lst})
        if u.path == "/v5/market/funding/history":
            end = int(q.get("endTime", str(int(time.time() * 1000)))); lst = []
            t = end // 28800000 * 28800000
            for k in range(200):
                lst.append({"symbol": q.get("symbol"), "fundingRate": "0.0001", "fundingRateTimestamp": str(t - k * 28800000)})
            return self.send({"category": "linear", "list": lst})
        if u.path.startswith("/v5/announcements"):
            return self.send({"list": [], "total": 0})
        self.send({}, 10001, "unknown path")

def _operand(ind_id, period):
    return {"type": "indicator", "field": "close", "id": ind_id, "params": [period], "line": 0, "shift": 0, "value": 0}

FAKE_RULES = {
    "notes": "The 'only trade with the trend' judgement is approximated by the EMA 20 / EMA 50 cross itself.",
    "strategies": [{
        "name": "EMA 20/50 trend follower", "direction": "both",
        "entry_long": {"mode": "all", "conditions": [{"left": _operand("ema", 20), "op": "crosses_above", "right": _operand("ema", 50)}]},
        "entry_short": {"mode": "all", "conditions": [{"left": _operand("ema", 20), "op": "crosses_below", "right": _operand("ema", 50)}]},
        "exit_long": {"mode": "all", "conditions": []}, "exit_short": {"mode": "all", "conditions": []},
        "stop": {"type": "atr", "value": 2, "period": 14}, "target": {"type": "r", "value": 2, "period": 14},
        "trail": {"type": "none", "value": 0, "period": 14}, "max_bars": 0, "risk_pct": 1}],
}

FAKE_STRATEGY = {
    "name": "EMA 20/50 trend follower",
    "summary": "Follow the trend when the fast EMA crosses the slow one, with a stop two ATRs away and a target at twice the risk.",
    "market_read": "Simulated market: trending phases alternate with quiet ranges.",
    "rules": ["Go long when EMA 20 crosses above EMA 50.", "Go short when EMA 20 crosses below EMA 50.",
              "Stop-loss 2 x ATR(14) from the entry.", "Take profit at 2 times the stop distance."],
    "examples": [], "levels": [],
    "current_setup": {"bias": "none", "trigger": "wait for the next EMA cross", "entry": 0, "stop_loss": 0, "take_profit": 0},
    "indicators": [{"id": "ema", "params": [20]}, {"id": "ema", "params": [50]}],
    "risks": ["Whipsaws in sideways markets.", "This is a simulated answer for testing."],
}

def fake_ai_reply(body):
    msgs = body.get("messages", [])
    system = msgs[0].get("content", "") if msgs else ""
    if "translate trading strategies" in system:
        return json.dumps(FAKE_RULES)
    if "strategy designer" in system:
        return json.dumps(FAKE_STRATEGY)
    if body.get("response_format") or "JSON" in (msgs[-1].get("content", "") if msgs else ""):
        return json.dumps({"ok": True})
    return "## Trend\nSimulated analysis: price is above both EMAs.\n\n- **Support** near the EMA 50\n- **Resistance** at the recent high"

if __name__ == "__main__":
    import sys
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8099
    ThreadingHTTPServer(("0.0.0.0", port), H).serve_forever()
