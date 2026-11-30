#include "ai/claude_cli.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <thread>
#include <vector>

#include "core/util.hpp"

extern char** environ;

namespace cw {

using json = nlohmann::json;

namespace {

bool isExecutable(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && ::access(p.c_str(), X_OK) == 0;
}

void setNonBlocking(int fd) { ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK); }

}  // namespace

std::string findClaude(const std::string& configured) {
    std::string name = configured.empty() ? "claude" : configured;
    if (name.find('/') != std::string::npos) {
        if (name[0] == '~') {
            const char* home = std::getenv("HOME");
            if (home) name = std::string(home) + name.substr(1);
        }
        return isExecutable(name) ? name : "";
    }
    std::vector<std::string> dirs;
    if (const char* path = std::getenv("PATH")) {
        std::stringstream ss(path);
        std::string d;
        while (std::getline(ss, d, ':'))
            if (!d.empty()) dirs.push_back(d);
    }
    // Desktop launchers often start apps with a minimal PATH.
    if (const char* home = std::getenv("HOME")) {
        dirs.push_back(std::string(home) + "/.local/bin");
        dirs.push_back(std::string(home) + "/.claude/local");
        dirs.push_back(std::string(home) + "/.npm-global/bin");
    }
    dirs.push_back("/usr/local/bin");
    dirs.push_back("/usr/bin");
    for (const auto& d : dirs) {
        std::string p = d + "/" + name;
        if (isExecutable(p)) return p;
    }
    return "";
}

ClaudeResult parseClaudeOutput(const std::string& out) {
    ClaudeResult r;
    // The CLI prints a single JSON object; be tolerant of stray lines before it.
    size_t start = out.find('{');
    if (start == std::string::npos) {
        r.error = "Claude CLI printed no JSON: " + out.substr(0, 300);
        return r;
    }
    try {
        json j = json::parse(out.substr(start));
        r.costUsd = j.value("total_cost_usd", 0.0);
        r.durationSec = j.value("duration_ms", 0.0) / 1000.0;
        if (j.contains("result") && j["result"].is_string()) r.text = j["result"].get<std::string>();
        if (j.contains("structured_output") && j["structured_output"].is_object()) r.structured = j["structured_output"];
        bool isError = j.value("is_error", false);
        std::string subtype = j.value("subtype", std::string("success"));
        if (isError || subtype != "success") {
            r.error = "Claude CLI error (" + subtype + ")" + (r.text.empty() ? "" : ": " + r.text.substr(0, 400));
            return r;
        }
        // Fallback: if no structured_output field, try to read JSON from the text.
        if (r.structured.is_null() && !r.text.empty()) {
            size_t a = r.text.find('{'), b = r.text.rfind('}');
            if (a != std::string::npos && b != std::string::npos && b > a) {
                try {
                    r.structured = json::parse(r.text.substr(a, b - a + 1));
                } catch (...) {
                }
            }
        }
        r.ok = true;
    } catch (const std::exception& e) {
        r.error = std::string("could not parse Claude CLI output: ") + e.what();
    }
    return r;
}

ClaudeResult runClaude(const ClaudeRequest& req, const std::atomic<bool>* cancel) {
    ClaudeResult res;
    std::string exe = findClaude(req.cliPath);
    if (exe.empty()) {
        res.error = "Claude CLI not found (looked for '" + req.cliPath +
                    "'). Install Claude Code or set its path in Settings > Claude.";
        return res;
    }

    std::vector<std::string> args = {exe,          "-p",
                                     "--output-format", "json",
                                     "--safe-mode",     "--tools",
                                     "",                "--no-session-persistence",
                                     "--permission-prompts", "none"};
    if (!req.model.empty()) args.insert(args.end(), {"--model", req.model});
    if (!req.effort.empty()) args.insert(args.end(), {"--effort", req.effort});
    if (!req.systemPrompt.empty()) args.insert(args.end(), {"--system-prompt", req.systemPrompt});
    if (!req.jsonSchema.empty()) args.insert(args.end(), {"--json-schema", req.jsonSchema});
    if (req.maxBudgetUsd > 0) args.insert(args.end(), {"--max-budget-usd", fmt(req.maxBudgetUsd, 2)});

    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(a.data());
    argv.push_back(nullptr);

    int inPipe[2], outPipe[2], errPipe[2];
    if (::pipe2(inPipe, O_CLOEXEC) || ::pipe2(outPipe, O_CLOEXEC) || ::pipe2(errPipe, O_CLOEXEC)) {
        res.error = std::string("pipe failed: ") + std::strerror(errno);
        return res;
    }

    // Run in a private, empty working directory so no project files or
    // CLAUDE.md are picked up.
    std::string workdir = dataDir() + "/claude-workdir";
    ::mkdir(workdir.c_str(), 0700);

    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, inPipe[0], 0);
    posix_spawn_file_actions_adddup2(&fa, outPipe[1], 1);
    posix_spawn_file_actions_adddup2(&fa, errPipe[1], 2);
    posix_spawn_file_actions_addchdir_np(&fa, workdir.c_str());

    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    // Own process group so a timeout can stop any helpers it starts.
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK);
    posix_spawnattr_setpgroup(&attr, 0);
    sigset_t defaults, empty;
    sigemptyset(&defaults);
    sigaddset(&defaults, SIGPIPE);
    posix_spawnattr_setsigdefault(&attr, &defaults);
    sigemptyset(&empty);
    posix_spawnattr_setsigmask(&attr, &empty);

    pid_t pid = 0;
    int rc = posix_spawn(&pid, exe.c_str(), &fa, &attr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    ::close(inPipe[0]);
    ::close(outPipe[1]);
    ::close(errPipe[1]);
    if (rc != 0) {
        ::close(inPipe[1]);
        ::close(outPipe[0]);
        ::close(errPipe[0]);
        res.error = std::string("could not start Claude CLI: ") + std::strerror(rc);
        return res;
    }

    setNonBlocking(inPipe[1]);
    setNonBlocking(outPipe[0]);
    setNonBlocking(errPipe[0]);

    const std::string& input = req.prompt;
    size_t written = 0;
    int inFd = inPipe[1];
    if (input.empty()) {
        ::close(inFd);
        inFd = -1;
    }
    std::string out, err;
    bool outOpen = true, errOpen = true;
    double started = monoSeconds();
    bool killed = false;
    std::string killReason;
    char buf[16384];

    while (outOpen || errOpen) {
        if (!killed) {
            if (cancel && cancel->load()) killReason = "cancelled";
            else if (monoSeconds() - started > req.timeoutSec)
                killReason = "timed out after " + std::to_string(req.timeoutSec) + " s";
            if (!killReason.empty()) {
                ::kill(-pid, SIGTERM);
                killed = true;
                if (inFd >= 0) {
                    ::close(inFd);
                    inFd = -1;
                }
            }
        }
        pollfd fds[3];
        int n = 0;
        int outIdx = -1, errIdx = -1, inIdx = -1;
        if (outOpen) {
            outIdx = n;
            fds[n++] = {outPipe[0], POLLIN, 0};
        }
        if (errOpen) {
            errIdx = n;
            fds[n++] = {errPipe[0], POLLIN, 0};
        }
        if (inFd >= 0) {
            inIdx = n;
            fds[n++] = {inFd, POLLOUT, 0};
        }
        ::poll(fds, n, 200);

        if (inIdx >= 0 && (fds[inIdx].revents & (POLLOUT | POLLERR | POLLHUP))) {
            ssize_t w = ::write(inFd, input.data() + written, input.size() - written);
            if (w > 0) written += static_cast<size_t>(w);
            if (w < 0 && errno != EAGAIN) written = input.size();  // child closed stdin
            if (written >= input.size()) {
                ::close(inFd);
                inFd = -1;
            }
        }
        auto drain = [&](int idx, int fd, std::string& dst, bool& open) {
            if (idx < 0 || !(fds[idx].revents & (POLLIN | POLLHUP | POLLERR))) return;
            for (;;) {
                ssize_t r = ::read(fd, buf, sizeof(buf));
                if (r > 0) {
                    dst.append(buf, static_cast<size_t>(r));
                    continue;
                }
                if (r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR)) open = false;
                break;
            }
        };
        drain(outIdx, outPipe[0], out, outOpen);
        drain(errIdx, errPipe[0], err, errOpen);

        if (killed && monoSeconds() - started > req.timeoutSec + 5) {
            ::kill(-pid, SIGKILL);
            break;
        }
    }
    if (inFd >= 0) ::close(inFd);
    ::close(outPipe[0]);
    ::close(errPipe[0]);

    int status = 0;
    for (int i = 0; i < 50; ++i) {
        pid_t w = ::waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (i == 30) ::kill(-pid, SIGKILL);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }

    if (killed) {
        res.error = "Claude CLI " + killReason;
        return res;
    }
    res = parseClaudeOutput(out);
    res.durationSec = monoSeconds() - started;
    if (!res.ok && res.error.find("no JSON") != std::string::npos && !err.empty())
        res.error += " | stderr: " + err.substr(0, 400);
    return res;
}

}  // namespace cw
