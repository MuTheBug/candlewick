# Candlewick - plain Makefile build (no CMake needed).
#   make            build ./build/candlewick and ./build/candlewick_tests
#   make test       build and run the unit tests
#   make run        build and start the app
#   make clean
#
# Needs: g++ (C++20), pkg-config, SDL3, libcurl (with WebSocket support), OpenSSL, OpenGL.

CXX      ?= g++
BUILD    ?= build
OPT      ?= -O2 -g
CXXSTD   := -std=c++20
WARN     := -Wall -Wextra -Wno-unused-parameter
DEPFLAGS := -MMD -MP

PKGS     := sdl3 libcurl libcrypto
PKG_CFLAGS := $(shell pkg-config --cflags $(PKGS))
PKG_LIBS   := $(shell pkg-config --libs $(PKGS))
GL_LIBS    := $(shell pkg-config --libs gl 2>/dev/null || echo -lGL)

INCLUDES := -Isrc -Ithird_party -Ithird_party/imgui -Ithird_party/imgui/backends -Ithird_party/implot

CORE_SRC := \
	src/core/util.cpp src/core/log.cpp \
	src/net/http.cpp src/net/crypto.cpp src/net/crypto_portable.cpp src/net/ws_client.cpp \
	src/bybit/parse.cpp src/bybit/rest.cpp \
	src/indicators/indicators.cpp src/indicators/proof.cpp src/indicators/pulse.cpp \
	src/trading/paper_broker.cpp src/trading/bybit_broker.cpp src/trading/risk.cpp \
	src/ai/claude_cli.cpp src/ai/api_client.cpp src/ai/prompt.cpp src/ai/autopilot.cpp src/ai/strategy.cpp \
	src/market/market_data.cpp src/app/config.cpp \
	src/backtest/bars.cpp src/backtest/spec.cpp src/backtest/engine.cpp src/backtest/library.cpp src/backtest/lab.cpp src/backtest/lab_store.cpp src/backtest/runner.cpp src/backtest/scanner.cpp \
	src/news/news.cpp src/auto/auto_trader.cpp src/auto/watchdog.cpp src/notify/notifier.cpp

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

.PHONY: all test run clean

all: $(BUILD)/candlewick $(BUILD)/candlewick_tests

$(BUILD)/candlewick: $(CORE_OBJ) $(APP_OBJ) $(THIRD_OBJ)
	$(CXX) $^ -o $@ $(PKG_LIBS) $(GL_LIBS) -lpthread

$(BUILD)/candlewick_tests: $(CORE_OBJ) $(TEST_OBJ)
	$(CXX) $^ -o $@ $(PKG_LIBS) -lpthread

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

test: $(BUILD)/candlewick_tests
	./$(BUILD)/candlewick_tests

run: $(BUILD)/candlewick
	./$(BUILD)/candlewick

clean:
	rm -rf $(BUILD)

-include $(CORE_OBJ:.o=.d) $(APP_OBJ:.o=.d) $(THIRD_OBJ:.o=.d) $(TEST_OBJ:.o=.d)
