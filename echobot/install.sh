#!/bin/bash
# echobot 2.0 installer — asks which exchange to trade on, creates a
# virtualenv, installs dependencies, prepares bot/.env and runs the selftest.
# Safe to re-run (an existing bot/.env is never overwritten).
#
# Usage:  ./install.sh              interactive: prompts binance/bybit
#         ./install.sh bybit        non-interactive venue selection
set -euo pipefail
cd "$(dirname "$0")"

command -v python3 >/dev/null 2>&1 || { echo "ERROR: python3 is required"; exit 1; }

# --- pick the trading venue ---
VENUE="${1:-}"
if [ -z "$VENUE" ] && [ -t 0 ]; then
    read -rp "Which exchange will this bot trade on? [binance/bybit] (default: binance): " VENUE || true
fi
VENUE=$(printf '%s' "${VENUE:-binance}" | tr '[:upper:]' '[:lower:]')
case "$VENUE" in
    binance|bybit) ;;
    *) echo "ERROR: unknown exchange '${VENUE}' — use binance or bybit"; exit 1 ;;
esac
echo "==> exchange: ${VENUE}"

echo "==> creating virtualenv (bot/venv)"
python3 -m venv bot/venv
bot/venv/bin/pip install --quiet --upgrade pip
echo "==> installing dependencies (requests, numpy, pandas)"
bot/venv/bin/pip install --quiet -r bot/requirements.txt

if [ ! -f bot/.env ]; then
    cp bot/.env.example bot/.env
    chmod 600 bot/.env
    sed -i "s/^EXCHANGE=.*/EXCHANGE=${VENUE}/" bot/.env
    echo "==> created bot/.env with EXCHANGE=${VENUE} — EDIT IT before running"
else
    echo "==> keeping existing bot/.env (never overwritten)."
    echo "    To switch venue, edit its EXCHANGE= line to '${VENUE}'."
fi

echo "==> running offline selftest"
(cd bot && venv/bin/python3 run.py --selftest)

if [ "${VENUE}" = "bybit" ]; then
    KEYHINT="BYBIT_API_KEY / BYBIT_API_SECRET (keep BYBIT_TESTNET=true at first)"
else
    KEYHINT="BINANCE_API_KEY / BINANCE_API_SECRET (keep BINANCE_TESTNET=true at first)"
fi
cat <<EOF

Installed for ${VENUE}. Next steps (the bot ships SAFE: DRY_RUN=true, TESTNET=true):
  1. edit bot/.env       — fill in ${KEYHINT} and TG_TOKEN
  2. cd bot && venv/bin/python3 run.py --signal    # compute target weights once (no trading)
  3. cd bot && venv/bin/python3 run.py             # start the bot; send /help in Telegram
For 24/7 operation: see echobot.service.example and INSTALL.md.
EOF
