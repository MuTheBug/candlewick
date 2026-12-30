#!/bin/sh
# The app's engine against the simulated exchange. Usage: test_engine.sh BINARY  (make test-engine)
set -e
D=$(mktemp -d)
PORT=${PORT:-8098}
python3 "$(dirname "$0")/../android/tools/fake_bybit.py" "$PORT" >/dev/null 2>&1 &
P=$!
trap 'kill $P; rm -rf "$D"' EXIT
export CANDLEWICK_BYBIT_REST=http://127.0.0.1:$PORT CANDLEWICK_BYBIT_WS=ws://127.0.0.1:$PORT/v5/public/
export CANDLEWICK_LIMIT_SECONDS=6  # limit orders for 6 seconds instead of 15 minutes
export CANDLEWICK_STOP_SECONDS=3   # the emergency stop waits 3 seconds instead of 5 minutes
sleep 1
for step in before update resume stopped; do "$1" "$D" $step; done
# Decided for the next full hour, however far away that is.
CANDLEWICK_EARLY_SECONDS=3599.9 "$1" "$D" early
