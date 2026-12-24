#include "core/util.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>
#if defined(__ANDROID__) || defined(__GLIBC__)
#include <malloc.h>
#endif

namespace cw {

void giveBackMemory() {
#if defined(__ANDROID__)
    mallopt(M_PURGE, 0);
#elif defined(__GLIBC__)
    malloc_trim(0);
#endif
}

double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(system_clock::now().time_since_epoch()).count();
}

int64_t nowMillis() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

double monoSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

double toDouble(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    if (s.empty()) return 0.0;
    if (s.front() == '+') s.remove_prefix(1);
#if defined(__ANDROID__)
    // The NDK's libc++ has no floating-point from_chars. Bionic's strtod always
    // uses the C locale, so '.' is the decimal point there too.
    std::string tmp(s.substr(0, 64));
    char* end = nullptr;
    double out = std::strtod(tmp.c_str(), &end);
    if (end == tmp.c_str() || !std::isfinite(out)) return 0.0;
    return out;
#else
    double out = 0.0;
    auto res = std::from_chars(s.data(), s.data() + s.size(), out);
    if (res.ec != std::errc()) return 0.0;
    return out;
#endif
}

int decimalsOf(std::string_view step) {
    auto dot = step.find('.');
    if (dot == std::string_view::npos) return 0;
    auto frac = step.substr(dot + 1);
    // Ignore trailing zeros: "0.0100" -> 2.
    while (!frac.empty() && frac.back() == '0') frac.remove_suffix(1);
    return static_cast<int>(frac.size());
}

int decimalsForStep(double step) {
    if (!(step > 0)) return 2;
    for (int d = 0; d <= 12; ++d) {
        double scaled = step * std::pow(10.0, d);
        if (std::fabs(scaled - std::round(scaled)) < 1e-9 * std::max(1.0, scaled)) return d;
    }
    return 12;
}

double floorToStep(double value, double step) {
    if (!(step > 0)) return value;
    double n = std::floor(value / step + 1e-9);
    return n * step;
}

double roundToStep(double value, double step) {
    if (!(step > 0)) return value;
    return std::round(value / step) * step;
}

std::string fmt(double value, int decimals) {
    if (!std::isfinite(value)) return "-";
    decimals = std::clamp(decimals, 0, 12);
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, value);
    // Avoid "-0.00".
    std::string s(buf);
    bool allZero = std::all_of(s.begin(), s.end(), [](char c) { return c == '-' || c == '0' || c == '.'; });
    if (allZero && !s.empty() && s[0] == '-') s.erase(0, 1);
    return s;
}

std::string formatStepFloor(double value, double step, int decimals) {
    return fmt(floorToStep(value, step), decimals);
}

std::string formatStepRound(double value, double step, int decimals) {
    return fmt(roundToStep(value, step), decimals);
}

std::string fmtCompact(double value) {
    if (!std::isfinite(value)) return "-";
    double a = std::fabs(value);
    const char* suffix = "";
    double v = value;
    if (a >= 1e12) { v = value / 1e12; suffix = "T"; }
    else if (a >= 1e9) { v = value / 1e9; suffix = "B"; }
    else if (a >= 1e6) { v = value / 1e6; suffix = "M"; }
    else if (a >= 1e3) { v = value / 1e3; suffix = "K"; }
    char buf[64];
    if (*suffix) std::snprintf(buf, sizeof(buf), "%.2f%s", v, suffix);
    else std::snprintf(buf, sizeof(buf), a >= 100 ? "%.0f" : "%.2f", v);
    return buf;
}

std::string fmtTime(double unixSeconds, bool local, bool withSeconds) {
    std::time_t t = static_cast<std::time_t>(unixSeconds);
    std::tm tm{};
    if (local) localtime_r(&t, &tm);
    else gmtime_r(&t, &tm);
    char buf[64];
    std::strftime(buf, sizeof(buf), withSeconds ? "%Y-%m-%d %H:%M:%S" : "%Y-%m-%d %H:%M", &tm);
    return buf;
}

static std::string homeDir() {
    const char* h = std::getenv("HOME");
    return h ? h : ".";
}

static std::string ensureDir(const std::string& path) {
    std::error_code ec;
    std::filesystem::create_directories(path, ec);
    // Config may hold API keys; keep the directory private.
    ::chmod(path.c_str(), 0700);
    return path;
}

std::string configDir() {
    const char* x = std::getenv("XDG_CONFIG_HOME");
    std::string base = (x && *x) ? std::string(x) : homeDir() + "/.config";
    return ensureDir(base + "/candlewick");
}

std::string dataDir() {
    const char* x = std::getenv("XDG_DATA_HOME");
    std::string base = (x && *x) ? std::string(x) : homeDir() + "/.local/share";
    return ensureDir(base + "/candlewick");
}

std::optional<std::string> readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool writeFile(const std::string& path, const std::string& content, bool privateMode) {
    std::string tmp = path + ".tmp";
    int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, privateMode ? 0600 : 0644);
    if (fd < 0) return false;
    if (privateMode) ::fchmod(fd, 0600);
    size_t off = 0;
    while (off < content.size()) {
        ssize_t n = ::write(fd, content.data() + off, content.size() - off);
        if (n <= 0) {
            ::close(fd);
            ::unlink(tmp.c_str());
            return false;
        }
        off += static_cast<size_t>(n);
    }
    ::fsync(fd);
    ::close(fd);
    return ::rename(tmp.c_str(), path.c_str()) == 0;
}

bool appendLine(const std::string& path, const std::string& line) {
    std::ofstream out(path, std::ios::app);
    if (!out) return false;
    out << line << '\n';
    return static_cast<bool>(out);
}

std::string toUpper(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return std::string(s.substr(a, b - a));
}

}  // namespace cw
