// Runs the Claude Code CLI (`claude -p`) as a child process.
//
// The process is started without a shell, with every Claude Code tool
// disabled (`--tools ""`) and in safe mode (no CLAUDE.md, hooks, plugins or
// MCP servers), so Claude can only read the prompt we send and answer it.
// It cannot run commands, read files or place orders itself; orders are
// placed only by this app, after the risk manager approves a decision.
#pragma once

#include <atomic>
#include <nlohmann/json.hpp>
#include <string>

namespace cw {

struct ClaudeRequest {
    std::string cliPath = "claude";
    std::string model;          // empty = the CLI's default model
    std::string effort;         // empty, or low/medium/high/xhigh/max
    std::string systemPrompt;
    std::string prompt;         // sent on stdin
    std::string jsonSchema;     // empty = free text answer
    int timeoutSec = 240;
    double maxBudgetUsd = 0;    // 0 = no per-call budget
};

struct ClaudeResult {
    bool ok = false;
    std::string text;           // the model's answer ("result")
    nlohmann::json structured;  // parsed object when a schema was used
    double costUsd = 0;
    double durationSec = 0;
    std::string error;
};

// Resolves the CLI: an explicit path, then $PATH, then common install
// locations (~/.local/bin, ~/.claude/local). Returns empty if not found.
std::string findClaude(const std::string& configured);

// Blocking. Call from a background thread. `cancel` may be set from another
// thread to stop the child early.
ClaudeResult runClaude(const ClaudeRequest& req, const std::atomic<bool>* cancel = nullptr);

// Parses the JSON that `claude -p --output-format json` prints.
ClaudeResult parseClaudeOutput(const std::string& stdoutText);

}  // namespace cw
