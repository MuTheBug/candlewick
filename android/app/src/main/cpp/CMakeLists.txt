# The Candlewick trading core (shared with the desktop app) plus the Android
# glue: HTTP and WebSocket through OkHttp (JNI), a portable HMAC-SHA256 and the
# engine the Kotlin UI talks to.
cmake_minimum_required(VERSION 3.22.1)
project(candlewick_android CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(CW_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../.." ABSOLUTE)
set(CW_SRC "${CW_ROOT}/src")

add_library(candlewick SHARED
    # Core shared with the desktop app (everything except the ImGui UI, the
    # libcurl / OpenSSL transports and the Claude Code CLI runner).
    ${CW_SRC}/core/util.cpp
    ${CW_SRC}/core/log.cpp
    ${CW_SRC}/net/crypto_portable.cpp
    ${CW_SRC}/bybit/parse.cpp
    ${CW_SRC}/bybit/rest.cpp
    ${CW_SRC}/indicators/indicators.cpp
    ${CW_SRC}/indicators/proof.cpp
    ${CW_SRC}/indicators/pulse.cpp
    ${CW_SRC}/indicators/tide.cpp
    ${CW_SRC}/indicators/compass.cpp
    ${CW_SRC}/indicators/odds.cpp
    ${CW_SRC}/indicators/forecast.cpp
    ${CW_SRC}/indicators/gainers.cpp
    ${CW_SRC}/indicators/levels.cpp
    ${CW_SRC}/indicators/patterns.cpp
    ${CW_SRC}/indicators/turtle.cpp
    ${CW_SRC}/indicators/methods.cpp
    ${CW_SRC}/indicators/elliott.cpp
    ${CW_SRC}/trading/paper_broker.cpp
    ${CW_SRC}/trading/bybit_broker.cpp
    ${CW_SRC}/trading/risk.cpp
    ${CW_SRC}/trading/risk_setup.cpp
    ${CW_SRC}/ai/api_client.cpp
    ${CW_SRC}/ai/prompt.cpp
    ${CW_SRC}/ai/autopilot.cpp
    ${CW_SRC}/ai/strategy.cpp
    ${CW_SRC}/market/market_data.cpp
    ${CW_SRC}/market/flow_data.cpp
    ${CW_SRC}/app/config.cpp
    ${CW_SRC}/backtest/bars.cpp
    ${CW_SRC}/backtest/spec.cpp
    ${CW_SRC}/backtest/engine.cpp
    ${CW_SRC}/backtest/library.cpp
    ${CW_SRC}/backtest/lab.cpp
    ${CW_SRC}/backtest/lab_store.cpp
    ${CW_SRC}/backtest/runner.cpp
    ${CW_SRC}/backtest/scanner.cpp
    ${CW_SRC}/news/news.cpp
    ${CW_SRC}/auto/auto_trader.cpp
    ${CW_SRC}/auto/odds_watch.cpp
    ${CW_SRC}/auto/watchdog.cpp
    ${CW_SRC}/auto/echo.cpp
    ${CW_SRC}/auto/echo_trader.cpp
    ${CW_SRC}/notify/notifier.cpp
    ${CW_SRC}/notify/feed.cpp
    # The engine the UI talks to (the VPS server runs the same one).
    ${CW_SRC}/engine/engine.cpp
    # Android glue.
    claude_cli_android.cpp
    jni_env.cpp
    http_android.cpp
    ws_android.cpp
    jni_bridge.cpp
)

target_include_directories(candlewick PRIVATE ${CW_SRC} ${CW_ROOT}/third_party ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(candlewick PRIVATE CW_PORTABLE_CRYPTO=1 CW_ANDROID=1)
target_compile_options(candlewick PRIVATE -Wall -Wno-unused-parameter -O2)
target_link_libraries(candlewick android log z)
