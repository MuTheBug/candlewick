#include "core/log.hpp"

#include <cstdio>

#include "core/util.hpp"

namespace cw {

static const char* levelName(LogLevel l) {
    switch (l) {
        case LogLevel::Info: return "INFO";
        case LogLevel::Warn: return "WARN";
        case LogLevel::Error: return "ERROR";
        case LogLevel::Trade: return "TRADE";
        case LogLevel::AI: return "AI";
    }
    return "?";
}

Log& Log::get() {
    static Log instance;
    return instance;
}

void Log::setFile(const std::string& path) {
    std::lock_guard lock(mu_);
    filePath_ = path;
}

void Log::write(LogLevel level, std::string text) {
    double t = nowSeconds();
    std::string path;
    {
        std::lock_guard lock(mu_);
        entries_.push_back({t, level, text});
        while (entries_.size() > 2000) entries_.pop_front();
        ++version_;
        path = filePath_;
    }
    std::string line = fmtTime(t, true, true) + " [" + levelName(level) + "] " + text;
    std::fprintf(stderr, "%s\n", line.c_str());
    if (!path.empty()) appendLine(path, line);
}

std::vector<LogEntry> Log::snapshot() const {
    std::lock_guard lock(mu_);
    return {entries_.begin(), entries_.end()};
}

size_t Log::version() const {
    std::lock_guard lock(mu_);
    return version_;
}

void logInfo(std::string text) { Log::get().write(LogLevel::Info, std::move(text)); }
void logWarn(std::string text) { Log::get().write(LogLevel::Warn, std::move(text)); }
void logError(std::string text) { Log::get().write(LogLevel::Error, std::move(text)); }
void logTrade(std::string text) { Log::get().write(LogLevel::Trade, std::move(text)); }
void logAI(std::string text) { Log::get().write(LogLevel::AI, std::move(text)); }

}  // namespace cw
