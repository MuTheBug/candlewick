#!/bin/sh
# Builds the Android engine (the shared core + the JNI glue) for the desktop
# JVM, so the screenshot test can run the real app on this computer:
#
#   python3 tools/fake_bybit.py &            # simulated market data on :8099
#   tools/build-host-engine.sh               # -> build/host-engine/libcandlewick.so
#   ./gradlew testDebugUnitTest -PhostNative=$PWD/build/host-engine
#   # images: app/screens/*.png
#
# Needs g++ (C++20), zlib and a JDK (JAVA_HOME or the one on PATH).
set -e
cd "$(dirname "$0")/.."
ROOT=..
OUT=build/host-engine
JDK=${JAVA_HOME:-$(dirname "$(dirname "$(readlink -f "$(command -v javac)")")")}
mkdir -p "$OUT/obj" "$OUT/stub/android"
# The only Android header the glue uses.
cat > "$OUT/stub/android/log.h" <<'H'
#pragma once
#include <cstdio>
#define ANDROID_LOG_WARN 5
#define ANDROID_LOG_ERROR 6
#define __android_log_print(prio, tag, ...) std::fprintf(stderr, __VA_ARGS__)
H
CORE="core/util core/log net/crypto_portable bybit/parse bybit/rest indicators/indicators indicators/proof indicators/pulse indicators/tide indicators/compass indicators/odds indicators/forecast indicators/gainers indicators/levels indicators/patterns indicators/turtle indicators/methods indicators/elliott trading/paper_broker
 trading/bybit_broker trading/risk trading/risk_setup ai/api_client ai/prompt ai/autopilot ai/strategy market/market_data market/flow_data app/config
 backtest/bars backtest/spec backtest/engine backtest/library backtest/lab backtest/lab_store backtest/runner backtest/scanner news/news
 auto/auto_trader auto/odds_watch auto/echo auto/echo_trader auto/watchdog notify/notifier notify/feed engine/engine"
GLUE="claude_cli_android jni_env http_android ws_android jni_bridge"
FLAGS="-std=c++20 -O1 -fPIC -DCW_PORTABLE_CRYPTO=1 -DCW_ANDROID=1 -I$OUT/stub -I$ROOT/src -I$ROOT/third_party -Iapp/src/main/cpp -I$JDK/include -I$JDK/include/linux"
for f in $CORE; do echo "$ROOT/src/$f.cpp"; done > "$OUT/sources"
for f in $GLUE; do echo "app/src/main/cpp/$f.cpp"; done >> "$OUT/sources"
# Object names keep the directory: src/backtest/engine.cpp and cpp/engine.cpp both exist.
rm -f "$OUT"/obj/*.o
xargs -P "$(nproc)" -I{} sh -c "g++ $FLAGS -c {} -o $OUT/obj/\$(echo {} | tr ./ __).o" < "$OUT/sources"
g++ -shared -o "$OUT/libcandlewick.so" "$OUT"/obj/*.o -lpthread -lz
echo "built $OUT/libcandlewick.so"
