# Candlewick - plain Makefile build (no CMake needed).
#   make            build ./build/candlewick and ./build/candlewick_tests
#   make test       build and run the unit tests
#   make run        build and start the app
#   make server     build ./build/candlewick-server (the engine for a VPS; no SDL3 or OpenGL needed)
#   make clean
#
# Needs: g++ (C++20), pkg-config, SDL3, libcurl, OpenSSL, OpenGL.
# The tests and the server need only libcurl, OpenSSL and zlib.

CXX      ?= g++
BUILD    ?= build
OPT      ?= -O2 -g
CXXSTD   := -std=c++20
WARN     := -Wall -Wextra -Wno-unused-parameter
DEPFLAGS := -MMD -MP

PKGS     := sdl3 libcurl libssl libcrypto
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS) 2>/dev/null)
PKG_LIBS   := $(shell pkg-config --libs $(PKGS) 2>/dev/null)
GL_LIBS    := $(shell pkg-config --libs gl 2>/dev/null || echo -lGL)
# Without SDL3 (a VPS, a test machine): the tests and the server still build.
NET_LIBS    := $(shell pkg-config --libs libcurl libssl libcrypto 2>/dev/null || echo -lcurl -lssl -lcrypto)
SERVER_LIBS := $(shell pkg-config --libs libcurl libssl libcrypto zlib 2>/dev/null || echo -lcurl -lssl -lcrypto -lz)

INCLUDES := -Isrc -Ithird_party -Ithird_party/imgui -Ithird_party/imgui/backends -Ithird_party/implot

CORE_SRC := \
	src/core/util.cpp src/core/log.cpp \
	src/net/http.cpp src/net/crypto.cpp src/net/crypto_portable.cpp src/net/ws_client.cpp \
	src/bybit/parse.cpp src/bybit/rest.cpp \
	src/indicators/indicators.cpp src/indicators/proof.cpp src/indicators/pulse.cpp src/indicators/tide.cpp src/indicators/compass.cpp src/indicators/odds.cpp src/indicators/forecast.cpp src/indicators/gainers.cpp src/indicators/levels.cpp src/indicators/patterns.cpp src/indicators/turtle.cpp src/indicators/elliott.cpp \
	src/trading/paper_broker.cpp src/trading/bybit_broker.cpp src/trading/risk.cpp src/trading/risk_setup.cpp \
	src/ai/claude_cli.cpp src/ai/api_client.cpp src/ai/prompt.cpp src/ai/autopilot.cpp src/ai/strategy.cpp \
	src/market/market_data.cpp src/app/config.cpp \
	src/backtest/bars.cpp src/backtest/spec.cpp src/backtest/engine.cpp src/backtest/library.cpp src/backtest/lab.cpp src/backtest/lab_store.cpp src/backtest/runner.cpp src/backtest/scanner.cpp \
	src/news/news.cpp src/auto/claims.cpp src/auto/auto_trader.cpp src/auto/odds_watch.cpp src/auto/watchdog.cpp src/auto/echo.cpp src/auto/echo_trader.cpp src/auto/flow.cpp src/auto/flow_trader.cpp src/auto/learned.cpp src/auto/hours.cpp src/notify/notifier.cpp src/notify/feed.cpp

# The VPS server: the Android app's engine behind HTTPS.
SERVER_SRC := src/engine/engine.cpp src/server/identity.cpp src/server/https.cpp src/server/frame_delta.cpp \
	src/server/server.cpp src/server/main.cpp
# What that engine needs of the core: no Auto Trader, scans, Lab or runner (those are the desktop's).
ENGINE_CORE := $(filter-out src/ai/autopilot.cpp src/ai/strategy.cpp src/trading/risk_setup.cpp \
	src/backtest/engine.cpp src/backtest/library.cpp src/backtest/lab.cpp src/backtest/lab_store.cpp src/backtest/runner.cpp \
	src/backtest/scanner.cpp src/auto/auto_trader.cpp src/auto/odds_watch.cpp src/auto/watchdog.cpp,$(CORE_SRC))
# Server parts the unit tests cover.
TESTED_SERVER_SRC := src/server/frame_delta.cpp src/server/identity.cpp

APP_SRC := src/main.cpp src/app/app.cpp src/app/app_trade.cpp src/app/app_ai.cpp src/app/app_lab.cpp src/app/app_auto.cpp \
	src/app/chart_view.cpp src/app/theme.cpp

THIRD_SRC := \
	third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp \
	third_party/imgui/imgui_widgets.cpp third_party/imgui/imgui_demo.cpp \
	third_party/imgui/backends/imgui_impl_sdl3.cpp third_party/imgui/backends/imgui_impl_opengl3.cpp \
	third_party/imgui/misc/imgui_stdlib.cpp \
	third_party/implot/implot.cpp third_party/implot/implot_items.cpp

TEST_SRC := tests/test_main.cpp

CORE_OBJ  := $(CORE_SRC:%.cpp=$(BUILD)/obj/%.o)
APP_OBJ   := $(APP_SRC:%.cpp=$(BUILD)/obj/%.o)
THIRD_OBJ := $(THIRD_SRC:%.cpp=$(BUILD)/obj/%.o)
TEST_OBJ  := $(TEST_SRC:%.cpp=$(BUILD)/obj/%.o)
SERVER_OBJ := $(SERVER_SRC:%.cpp=$(BUILD)/obj/%.o) $(ENGINE_CORE:%.cpp=$(BUILD)/obj/%.o)
TESTED_SERVER_OBJ := $(TESTED_SERVER_SRC:%.cpp=$(BUILD)/obj/%.o)

.PHONY: all test test-engine run clean server

all: $(BUILD)/candlewick $(BUILD)/candlewick_tests

$(BUILD)/candlewick: $(CORE_OBJ) $(APP_OBJ) $(THIRD_OBJ)
	$(CXX) $^ -o $@ $(PKG_LIBS) $(GL_LIBS) -lpthread

$(BUILD)/candlewick_tests: $(CORE_OBJ) $(TESTED_SERVER_OBJ) $(TEST_OBJ)
	$(CXX) $^ -o $@ $(NET_LIBS) -lpthread

server: $(BUILD)/candlewick-server

$(BUILD)/candlewick-server: $(SERVER_OBJ)
	$(CXX) $^ -o $@ $(SERVER_LIBS) -lpthread

# Our code: warnings on.
$(BUILD)/obj/src/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXSTD) $(OPT) $(WARN) $(DEPFLAGS) $(INCLUDES) $(PKG_CFLAGS) -c $< -o $@

$(BUILD)/obj/tests/%.o: tests/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXSTD) $(OPT) $(WARN) $(DEPFLAGS) $(INCLUDES) $(PKG_CFLAGS) -c $< -o $@

# Vendored libraries: built as-is, warnings off.
$(BUILD)/obj/third_party/%.o: third_party/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXSTD) $(OPT) -w $(DEPFLAGS) $(INCLUDES) $(PKG_CFLAGS) -c $< -o $@

# The app's engine end to end, against the simulated exchange (needs python3).
$(BUILD)/candlewick_test_engine: $(filter-out $(BUILD)/obj/src/server/main.o,$(SERVER_OBJ)) $(BUILD)/obj/tests/test_engine.o
	$(CXX) $^ -o $@ $(SERVER_LIBS) -lpthread

test-engine: $(BUILD)/candlewick_test_engine
	sh tests/test_engine.sh $(BUILD)/candlewick_test_engine

# The Flow strategy's own download and decision with its clock set to the past, for strategy/rounds/x11.py.
$(BUILD)/x11: strategy/rounds/x11.cpp $(filter-out $(BUILD)/obj/src/server/main.o,$(SERVER_OBJ))
	$(CXX) $(CXXSTD) $(OPT) $(WARN) $(INCLUDES) $^ -Wl,--wrap=_ZN2cw10nowSecondsEv -Wl,--wrap=_ZN2cw11monoSecondsEv -o $@ $(SERVER_LIBS) -lpthread

# The learned engine on markets from Python, for strategy/rounds/y4.py.
$(BUILD)/y4: strategy/rounds/y4.cpp $(BUILD)/obj/src/auto/learned.o $(BUILD)/obj/src/core/util.o
	$(CXX) $(CXXSTD) $(OPT) $(WARN) $(INCLUDES) $^ -o $@ $(NET_LIBS) -lpthread

# The orders of a rebalance against a stand-in for Bybit.
$(BUILD)/candlewick_test_orders: $(CORE_OBJ) $(BUILD)/obj/tests/test_orders.o
	$(CXX) $^ -o $@ $(NET_LIBS) -lpthread

test: $(BUILD)/candlewick_tests $(BUILD)/candlewick_test_orders
	./$(BUILD)/candlewick_tests
	./$(BUILD)/candlewick_test_orders

run: $(BUILD)/candlewick
	./$(BUILD)/candlewick

clean:
	rm -rf $(BUILD)

-include $(CORE_OBJ:.o=.d) $(APP_OBJ:.o=.d) $(THIRD_OBJ:.o=.d) $(TEST_OBJ:.o=.d) $(SERVER_OBJ:.o=.d) $(BUILD)/obj/tests/test_orders.d $(BUILD)/obj/tests/test_engine.d
