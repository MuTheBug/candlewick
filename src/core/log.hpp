// Thread-safe in-memory log (shown in the UI) mirrored to a file.
#pragma once

#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace cw {

enum class LogLevel { Info, Warn, Error, Trade, AI };

struct LogEntry {
    double time;
    LogLevel level;
    std::string text;
};

class Log {
public:
    static Log& get();

    void setFile(const std::string& path);
    void write(LogLevel level, std::string text);
    std::vector<LogEntry> snapshot() const;
    size_t version() const;

private:
    mutable std::mutex mu_;
    std::deque<LogEntry> entries_;
    std::string filePath_;
    size_t version_ = 0;
};

void logInfo(std::string text);
void logWarn(std::string text);
void logError(std::string text);
void logTrade(std::string text);
void logAI(std::string text);

}  // namespace cw
