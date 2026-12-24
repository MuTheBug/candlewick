// Small helpers: clocks, number formatting, file paths and file IO.
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace cw {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

inline bool isNum(double x) { return std::isfinite(x); }

double nowSeconds();         // wall clock, Unix seconds with fraction
int64_t nowMillis();         // wall clock, Unix milliseconds
double monoSeconds();        // monotonic clock for timers

// Hands memory that is free again back to the system instead of keeping it for later: after a piece of work that took much.
void giveBackMemory();

// Parses a decimal number; returns 0 for empty or malformed text.
double toDouble(std::string_view s);

// Number of decimals in a step string such as "0.001" -> 3, "1" -> 0, "0.5" -> 1.
int decimalsOf(std::string_view step);

// Decimals needed to show a step given as a double (used when the string form
// is not available).
int decimalsForStep(double step);

// Rounds `value` down to a multiple of `step` (with a small tolerance so that
// 0.3 / 0.1 does not become 2.9999) and prints it with exactly `decimals`
// decimals, never in scientific notation.
std::string formatStepFloor(double value, double step, int decimals);

// Rounds `value` to the nearest multiple of `step` and prints it.
std::string formatStepRound(double value, double step, int decimals);

double floorToStep(double value, double step);
double roundToStep(double value, double step);

// Fixed-point formatting helper: fmt(1234.5, 2) -> "1234.50".
std::string fmt(double value, int decimals);

// Compact human formatting for large numbers: 1.23K, 4.56M, 7.8B.
std::string fmtCompact(double value);

// "2026-11-30 14:05:00" in local or UTC time.
std::string fmtTime(double unixSeconds, bool local = true, bool withSeconds = false);

// Directory helpers. They create the directory on first use.
std::string configDir();  // $XDG_CONFIG_HOME/candlewick or ~/.config/candlewick
std::string dataDir();    // $XDG_DATA_HOME/candlewick  or ~/.local/share/candlewick

std::optional<std::string> readFile(const std::string& path);

// Writes atomically (temp file + rename). When `privateMode` is true the file
// is created with permissions 0600 so other users cannot read it.
bool writeFile(const std::string& path, const std::string& content, bool privateMode = false);

bool appendLine(const std::string& path, const std::string& line);

std::string toUpper(std::string s);
std::string trim(std::string_view s);

}  // namespace cw
