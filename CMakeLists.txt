cmake_minimum_required(VERSION 3.20)
project(candlewick VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
find_package(CURL REQUIRED)
find_package(OpenSSL REQUIRED)
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

# ---- Vendored libraries -------------------------------------------------------
add_library(imgui_implot STATIC
  third_party/imgui/imgui.cpp
  third_party/imgui/imgui_draw.cpp
  third_party/imgui/imgui_tables.cpp
  third_party/imgui/imgui_widgets.cpp
  third_party/imgui/imgui_demo.cpp
  third_party/imgui/backends/imgui_impl_sdl3.cpp
  third_party/imgui/backends/imgui_impl_opengl3.cpp
  third_party/imgui/misc/imgui_stdlib.cpp
  third_party/implot/implot.cpp
  third_party/implot/implot_items.cpp)
target_include_directories(imgui_implot PUBLIC
  third_party/imgui third_party/imgui/backends third_party/implot third_party)
target_link_libraries(imgui_implot PUBLIC PkgConfig::SDL3 OpenGL::GL)

# ---- Core (no GUI): market data, trading, indicators, Claude ------------------
add_library(candlewick_core STATIC
  src/core/util.cpp src/core/log.cpp
  src/net/http.cpp src/net/crypto.cpp src/net/crypto_portable.cpp src/net/ws_client.cpp
  src/bybit/parse.cpp src/bybit/rest.cpp
  src/indicators/indicators.cpp
  src/indicators/proof.cpp
  src/indicators/pulse.cpp
  src/indicators/tide.cpp
  src/indicators/compass.cpp
  src/indicators/odds.cpp
  src/indicators/forecast.cpp
  src/indicators/gainers.cpp
  src/indicators/levels.cpp
  src/indicators/patterns.cpp
  src/indicators/turtle.cpp
  src/indicators/elliott.cpp
  src/trading/paper_broker.cpp src/trading/bybit_broker.cpp src/trading/risk.cpp src/trading/risk_setup.cpp
  src/ai/claude_cli.cpp src/ai/api_client.cpp src/ai/prompt.cpp src/ai/autopilot.cpp src/ai/strategy.cpp
  src/market/market_data.cpp src/app/config.cpp
  src/backtest/bars.cpp src/backtest/spec.cpp src/backtest/engine.cpp src/backtest/library.cpp src/backtest/lab.cpp src/backtest/lab_store.cpp src/backtest/runner.cpp src/backtest/scanner.cpp
  src/news/news.cpp src/auto/claims.cpp src/auto/auto_trader.cpp src/auto/odds_watch.cpp src/auto/watchdog.cpp src/auto/echo.cpp src/auto/echo_trader.cpp src/auto/flow.cpp src/auto/flow_trader.cpp src/auto/learned.cpp src/auto/learned_models.cpp src/auto/learned_readings.cpp src/auto/hours.cpp src/notify/notifier.cpp src/notify/feed.cpp)
target_include_directories(candlewick_core PUBLIC src third_party)
target_link_libraries(candlewick_core PUBLIC CURL::libcurl OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
target_compile_options(candlewick_core PRIVATE -Wall -Wextra -Wno-unused-parameter)

# ---- App ------------------------------------------------------------------------
add_executable(candlewick
  src/main.cpp src/app/app.cpp src/app/app_trade.cpp src/app/app_ai.cpp src/app/app_lab.cpp src/app/app_auto.cpp
  src/app/chart_view.cpp src/app/theme.cpp)
target_link_libraries(candlewick PRIVATE candlewick_core imgui_implot)
target_compile_options(candlewick PRIVATE -Wall -Wextra -Wno-unused-parameter)

# ---- Tests ----------------------------------------------------------------------
enable_testing()
add_executable(candlewick_tests tests/test_main.cpp src/server/frame_delta.cpp src/server/identity.cpp)
target_link_libraries(candlewick_tests PRIVATE candlewick_core)
add_test(NAME unit COMMAND candlewick_tests)
add_executable(candlewick_test_orders tests/test_orders.cpp)
target_link_libraries(candlewick_test_orders PRIVATE candlewick_core)
add_test(NAME orders COMMAND candlewick_test_orders)

# ---- VPS server: the Android app's engine behind HTTPS ----------------------------
find_package(ZLIB REQUIRED)
add_executable(candlewick-server
  src/engine/engine.cpp src/server/identity.cpp src/server/https.cpp src/server/frame_delta.cpp
  src/server/server.cpp src/server/main.cpp)
target_link_libraries(candlewick-server PRIVATE candlewick_core OpenSSL::SSL ZLIB::ZLIB)
target_compile_options(candlewick-server PRIVATE -Wall -Wextra -Wno-unused-parameter)

install(TARGETS candlewick RUNTIME DESTINATION bin)
