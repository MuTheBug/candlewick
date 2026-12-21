// ai/claude_cli.hpp on Android: there is no Claude Code CLI on a phone, so
// Claude is reached through the Anthropic API (api_client.cpp) instead. The
// engine always sets useApi; these keep the shared core linking.
#include "ai/claude_cli.hpp"

namespace cw {

std::string findClaude(const std::string&) { return ""; }

ClaudeResult parseClaudeOutput(const std::string&) {
    ClaudeResult r;
    r.error = "the Claude Code CLI is not available on Android";
    return r;
}

ClaudeResult runClaude(const ClaudeRequest&, const std::atomic<bool>*) {
    ClaudeResult r;
    r.error = "The Claude Code CLI does not run on Android: choose Claude (API key) in Settings > AI.";
    return r;
}

}  // namespace cw
