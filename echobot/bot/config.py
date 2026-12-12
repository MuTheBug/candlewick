"""
Configuration for the echobot 2.0 live trading bot.

All settings come from environment variables (optionally loaded from a local `.env`
file next to this package). Nothing secret is hard-coded. SAFE DEFAULTS: the bot starts
in DRY_RUN mode (computes and reports orders but does NOT send them) and on TESTNET, so
you must consciously flip both to trade real money.
"""
from __future__ import annotations
import os
from dataclasses import dataclass, field


def parse_env_line(line):
    """Parse one .env line into (key, value), or None for blanks and comments.

    Values may be quoted. An unquoted value ends at the first ' #' or tab-'#', so
    `DRY_RUN=true   # comment` reads as `true` (1.1.x read the whole remainder, which
    turned the example's DRY_RUN/TESTNET lines into False)."""
    line = line.strip()
    if not line or line.startswith("#") or "=" not in line:
        return None
    k, v = line.split("=", 1)
    k, v = k.strip(), v.strip()
    if k.startswith("export "):
        k = k[len("export "):].strip()
    if v[:1] in ("'", '"'):
        q = v[0]
        end = v.find(q, 1)
        v = v[1:end] if end > 0 else v[1:]
    else:
        for i, ch in enumerate(v):
            if ch == "#" and (i == 0 or v[i - 1] in " \t"):
                v = v[:i]
                break
        v = v.strip()
    return k, v


def _load_dotenv():
    """Minimal .env loader (no dependency on python-dotenv)."""
    here = os.path.dirname(os.path.abspath(__file__))
    for path in (os.path.join(here, ".env"), os.path.join(os.getcwd(), ".env")):
        if os.path.exists(path):
            with open(path) as f:
                for line in f:
                    kv = parse_env_line(line)
                    if kv:
                        os.environ.setdefault(kv[0], kv[1])


_TRUE = ("1", "true", "yes", "on")
_FALSE = ("0", "false", "no", "off")


def _b(name, default):
    """Boolean setting. Anything that is not clearly true or false keeps the default,
    so a typo can never switch DRY_RUN or TESTNET off."""
    v = os.environ.get(name)
    if v is None:
        return bool(default)
    v = v.strip().lower()
    if v in _TRUE:
        return True
    if v in _FALSE:
        return False
    return bool(default)


def _f(name, default):
    try:
        return float(os.environ.get(name, default))
    except (TypeError, ValueError):
        return float(default)


def _i(name, default):
    try:
        return int(float(os.environ.get(name, default)))
    except (TypeError, ValueError):
        return int(default)


@dataclass
class Config:
    # --- Exchange ---
    exchange: str = "binance"             # "binance" or "bybit" (EXCHANGE env)
    api_key: str = ""
    api_secret: str = ""
    testnet: bool = True                  # SAFE DEFAULT: testnet
    recv_window: int = 5000

    # --- Telegram ---
    tg_token: str = ""
    tg_chat_ids: list = field(default_factory=list)   # authorized chat ids (whitelist)

    # --- Strategy / sizing (see strategy.py) ---
    target_vol: float = 0.80              # annualized vol target of the book: THE risk knob
    leverage: float = 1.0                 # extra multiplier on top of the vol target (/leverage)
    top_n: int = 8                        # positions held
    max_gross: float = 3.0                # hard cap on total |notional| / equity
    binance_leverage: int = 5             # per-symbol exchange leverage (margin headroom)
    min_history_days: int = 60
    min_dollar_vol: float = 20_000_000.0  # trailing-30d median quote-volume floor
    klines_limit: int = 300               # daily bars fetched per symbol for the signal
    max_lot_pct: float = 0.10             # skip coins whose smallest order is > 10% of equity
                                          # (small accounts: e.g. BTC's ~$100 minimum on $200)

    # --- Risk controls ---
    dry_run: bool = True                  # SAFE DEFAULT: do not send real orders
    max_drawdown_stop: float = 0.0        # optional breaker: flatten + pause past this DD (0 = off)
    trail_dd: float = 0.0                 # optional throttle: scale the book past this DD (0 = off)
    trail_throttle: float = 0.5           # scale factor while throttled
    min_order_usdt: float = 5.0           # skip dust orders below this notional
    rebalance_band: float = 0.10          # only resize a held name if |delta| > band * |target|
    exec_style: str = "maker"             # post-only limit first, market fallback ("market" to disable)
    maker_wait_s: int = 45                # seconds to wait for a maker fill before falling back

    # --- Schedule ---
    rebalance_utc_hour: int = 0           # rebalance time (UTC), after the daily close
    rebalance_utc_minute: int = 5
    rebalance_every_days: int = 1         # daily: the tested cadence
    summary_utc_hour: int = 8             # daily check-in summary alert time (UTC)
    poll_seconds: int = 10                # telegram long-poll / loop tick

    # --- Paths ---
    state_path: str = ""

    @classmethod
    def load(cls) -> "Config":
        _load_dotenv()
        here = os.path.dirname(os.path.abspath(__file__))
        chat_ids = [c.strip() for c in os.environ.get("TG_CHAT_IDS", "").split(",") if c.strip()]
        # pick credentials/testnet for the selected venue (Binance = default)
        exchange = os.environ.get("EXCHANGE", "binance").strip().lower()
        if exchange == "bybit":
            api_key = os.environ.get("BYBIT_API_KEY", os.environ.get("BINANCE_API_KEY", ""))
            api_secret = os.environ.get("BYBIT_API_SECRET", os.environ.get("BINANCE_API_SECRET", ""))
            testnet = _b("BYBIT_TESTNET", _b("BINANCE_TESTNET", True))
        else:
            api_key = os.environ.get("BINANCE_API_KEY", "")
            api_secret = os.environ.get("BINANCE_API_SECRET", "")
            testnet = _b("BINANCE_TESTNET", True)
        return cls(
            exchange=exchange,
            api_key=api_key,
            api_secret=api_secret,
            testnet=testnet,
            recv_window=_i("BINANCE_RECV_WINDOW", 5000),
            tg_token=os.environ.get("TG_TOKEN", ""),
            tg_chat_ids=chat_ids,
            target_vol=_f("TARGET_VOL", 0.80),
            leverage=_f("LEVERAGE", 1.0),
            top_n=max(1, _i("TOP_N", 8)),
            max_gross=_f("MAX_GROSS", 3.0),
            binance_leverage=_i("BINANCE_LEVERAGE", 5),
            min_history_days=_i("MIN_HISTORY_DAYS", 60),
            min_dollar_vol=_f("MIN_DOLLAR_VOL", 20_000_000.0),
            klines_limit=_i("KLINES_LIMIT", 300),
            max_lot_pct=_f("MAX_LOT_PCT", 0.10),
            dry_run=_b("DRY_RUN", True),
            max_drawdown_stop=_f("MAX_DRAWDOWN_STOP", 0.0),
            trail_dd=_f("TRAIL_DD", 0.0),
            trail_throttle=_f("TRAIL_THROTTLE", 0.5),
            min_order_usdt=_f("MIN_ORDER_USDT", 5.0),
            rebalance_band=_f("REBALANCE_BAND", 0.10),
            exec_style=os.environ.get("EXEC_STYLE", "maker").strip().lower(),
            maker_wait_s=_i("MAKER_WAIT_S", 45),
            rebalance_utc_hour=_i("REBALANCE_UTC_HOUR", 0),
            rebalance_utc_minute=_i("REBALANCE_UTC_MINUTE", 5),
            rebalance_every_days=max(1, _i("REBALANCE_EVERY_DAYS", 1)),
            summary_utc_hour=_i("SUMMARY_UTC_HOUR", 8),
            poll_seconds=_i("POLL_SECONDS", 10),
            state_path=os.environ.get("STATE_PATH", os.path.join(here, "state.json")),
        )

    def summary(self) -> str:
        net = "TESTNET" if self.testnet else "MAINNET"
        mode = "DRY-RUN" if self.dry_run else "LIVE"
        lev = f" x{self.leverage:g}" if self.leverage != 1.0 else ""
        return (f"venue={self.exchange} net={net} mode={mode} targetVol={self.target_vol:.0%}{lev} "
                f"top={self.top_n} maxGross={self.max_gross:g}x every={self.rebalance_every_days}d "
                f"rebal={self.rebalance_utc_hour:02d}:{self.rebalance_utc_minute:02d}UTC")
