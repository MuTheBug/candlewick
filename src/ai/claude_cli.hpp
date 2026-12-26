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

// One request to the configured AI. Despite the name it can also go to an
// OpenAI-compatible HTTP API (Qwen, DeepSeek, OpenRouter, a local Ollama...).
struct ClaudeRequest {
    // Provider: the Claude Code CLI (default) or an HTTP API: Anthropic's
    // Messages API when the base URL is api.anthropic.com, else OpenAI-compatible.
    bool useApi = false;
    std::string apiName = "AI";
    std::string apiBaseUrl;     // e.g. https://token-plan.ap-southeast-1.maas.aliyuncs.com/compatible-mode/v1
    std::string apiKey;
    int jsonMode = 1;           // 0 = prompt only, 1 = response_format json_object, 2 = json_schema
    std::string extraBody;      // JSON object merged into the request body

    std::string cliPath = "claude";
    std::string model;          // empty = the CLI's default model
    std::string effort;         // empty, or low/medium/high/xhigh/max (Claude CLI and Claude API)
    std::string systemPrompt;
    std::string prompt;         // sent on stdin
    std::string jsonSchema;     // empty = free text answer
    int timeoutSec = 240;
    double maxBudgetUsd = 0;    // 0 = no per-call budget
};

struct ClaudeResult {
    bool ok = false;
    long inputTokens = 0, outputTokens = 0;  // reported by API providers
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

// Sends the request to an OpenAI-compatible /chat/completions endpoint.
// With a schema, the reply must be a JSON object; one corrective retry is
// made if it is not.
ClaudeResult runOpenAICompatible(const ClaudeRequest& req, const std::atomic<bool>* cancel = nullptr);

// Sends the request to Claude through the Anthropic Messages API (base URL
// https://api.anthropic.com/v1, an Anthropic API key). With a schema the reply
// is constrained to it (structured outputs); a schema the API rejects falls
// back to asking for the JSON in the prompt.
ClaudeResult runAnthropic(const ClaudeRequest& req, const std::atomic<bool>* cancel = nullptr);

// True when an API base URL is Anthropic's (requests then use runAnthropic).
bool isAnthropicApi(const std::string& baseUrl);

// Runs the request on whichever provider it names.
ClaudeResult runAi(const ClaudeRequest& req, const std::atomic<bool>* cancel = nullptr);

// Pulls the first JSON object out of a model reply (handles ```json fences
// and text around it). Returns null json when there is none.
nlohmann::json extractJsonObject(const std::string& text, std::string* err = nullptr);

}  // namespace cw
