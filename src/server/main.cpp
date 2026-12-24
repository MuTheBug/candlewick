// candlewick-server: runs the Candlewick engine on a VPS for the Android app.
//
//   candlewick-server [run] [--data DIR] [--port N] [--bind ADDR] [--address HOST]
//   candlewick-server pair [--data DIR] [--address HOST] [--port N]   show the pairing code
//   candlewick-server new-token [--data DIR]                          unpair every phone
//   candlewick-server --version
//
// The install script (server/install.sh) sets it up as a systemd service that
// starts at boot and comes back if it ever stops. See server/README.md.
#include <signal.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <nlohmann/json.hpp>
#include <string>
#include <thread>
#include <vector>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "bybit/rest.hpp"
#include "core/log.hpp"
#include "core/util.hpp"
#include "engine/engine.hpp"
#include "net/http.hpp"
#include "server/https.hpp"
#include "server/identity.hpp"
#include "server/server.hpp"

extern char** environ;

namespace {

using json = nlohmann::json;
std::atomic<bool> g_quit{false};

void onSignal(int) { g_quit = true; }

struct Options {
    std::string command = "run";
    std::string data, bind, address;
    int port = 0;
};

std::string defaultData() {
    if (const char* d = std::getenv("CANDLEWICK_SERVER_DATA"); d && *d) return d;
    if (::geteuid() == 0) return "/var/lib/candlewick-server";
    const char* home = std::getenv("HOME");
    return std::string(home && *home ? home : ".") + "/.local/share/candlewick-server";
}

void mkdirs(const std::string& dir) {
    for (size_t i = 1; i <= dir.size(); ++i)
        if (i == dir.size() || dir[i] == '/') ::mkdir(dir.substr(0, i).c_str(), 0700);
}

void usage() {
    std::printf(
        "candlewick-server %s: the Candlewick engine on your VPS, for the Android app.\n\n"
        "  candlewick-server [run]     start (the install script runs it as a service)\n"
        "  candlewick-server pair      show the code that pairs the app with this server\n"
        "  candlewick-server new-token unpair every phone (pair again afterwards)\n\n"
        "Options: --data DIR (default %s)  --port N (8443)  --bind ADDR (all)\n"
        "         --address HOST (the address the phone uses; found automatically when the\n"
        "         server has a public IP)\n",
        cw::server::kServerVersion, defaultData().c_str());
}

// The port and address the service runs with, so `pair` shows the same ones.
json loadSettings(const std::string& data) {
    if (auto t = cw::readFile(data + "/server_settings.json")) try {
            return json::parse(*t);
        } catch (...) {
        }
    return json::object();
}

bool hasProgram(const char* name) {
    const char* path = std::getenv("PATH");
    std::string p = path ? path : "/usr/bin:/bin";
    size_t pos = 0;
    while (pos <= p.size()) {
        size_t c = p.find(':', pos);
        std::string dir = p.substr(pos, c == std::string::npos ? std::string::npos : c - pos);
        if (!dir.empty() && ::access((dir + "/" + name).c_str(), X_OK) == 0) return true;
        if (c == std::string::npos) break;
        pos = c + 1;
    }
    return false;
}

void printPairing(const std::string& data, const Options& opt) {
    std::string err;
    auto id = cw::server::loadOrCreate(data + "/server.json", &err);
    if (!id) {
        std::fprintf(stderr, "candlewick-server: %s\n", err.c_str());
        std::exit(1);
    }
    json s = loadSettings(data);
    int port = opt.port > 0 ? opt.port : s.value("port", 8443);
    std::string host = !opt.address.empty() ? opt.address : s.value("address", std::string());
    bool isPublic = !host.empty();
    if (host.empty()) host = cw::server::guessAddress(&isPublic);
    if (host.empty()) host = "YOUR-VPS-IP";
    std::string code = cw::server::pairingCode(host, port, *id);
    std::printf("\nPair the Candlewick app with this server\n\n");
    if (hasProgram("qrencode")) {
        std::printf("Scan this with your phone's camera and copy the text, or copy the code below:\n\n");
        std::fflush(stdout);
        pid_t pid;
        std::vector<std::string> args = {"qrencode", "-t", "ANSIUTF8", "-m", "2", code};
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(a.data());
        argv.push_back(nullptr);
        if (posix_spawnp(&pid, "qrencode", nullptr, nullptr, argv.data(), environ) == 0) {
            int st;
            ::waitpid(pid, &st, 0);
        }
    }
    std::printf("\n%s\n\n", code.c_str());
    std::printf("In the app: Settings > Run on my VPS > Paste the code > Connect.\n");
    if (!isPublic)
        std::printf("\nNote: %s may not be reachable from the internet (this server only sees a private address).\n"
                    "Put your VPS's public IP in the app, or run: candlewick-server pair --address <public IP>\n",
                    host.c_str());
    std::printf("Keep this code private: it controls your trading. Unpair everything with: candlewick-server new-token\n\n");
}

}  // namespace

int main(int argc, char** argv) {
#ifdef __GLIBC__
    mallopt(M_ARENA_MAX, 2);  // else each thread keeps free memory of its own, and a small VPS has 1 GB
#endif
    Options opt;
    std::vector<std::string> args(argv, argv + argc);
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto val = [&]() -> std::string {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "candlewick-server: %s needs a value\n", a.c_str());
                std::exit(2);
            }
            return argv[++i];
        };
        if (a == "--data") opt.data = val();
        else if (a == "--port") opt.port = std::atoi(val().c_str());
        else if (a == "--bind") opt.bind = val();
        else if (a == "--address") opt.address = val();
        else if (a == "--version" || a == "version") {
            std::printf("candlewick-server %s\n", cw::server::kServerVersion);
            return 0;
        } else if (a == "-h" || a == "--help" || a == "help") {
            usage();
            return 0;
        } else if (a == "run" || a == "pair" || a == "new-token") opt.command = a;
        else {
            std::fprintf(stderr, "candlewick-server: unknown option %s\n\n", a.c_str());
            usage();
            return 2;
        }
    }
    if (opt.port < 0 || opt.port > 65535) {
        std::fprintf(stderr, "candlewick-server: bad port\n");
        return 2;
    }
    ::umask(077);  // everything this server writes (keys included) is for its owner only
    const std::string data = opt.data.empty() ? defaultData() : opt.data;
    mkdirs(data);

    if (opt.command == "pair") {
        printPairing(data, opt);
        return 0;
    }
    if (opt.command == "new-token") {
        std::string err;
        auto id = cw::server::loadOrCreate(data + "/server.json", &err);
        if (!id) {
            std::fprintf(stderr, "candlewick-server: %s\n", err.c_str());
            return 1;
        }
        auto t = cw::readFile(data + "/server.json");
        json j = json::parse(*t);
        j["token"] = cw::server::randomToken(32);
        if (!cw::writeFile(data + "/server.json", j.dump(1), true)) {
            std::fprintf(stderr, "candlewick-server: cannot write %s/server.json\n", data.c_str());
            return 1;
        }
        std::printf("New token made: every paired phone is unpaired.\n"
                    "Restart the service (sudo systemctl restart candlewick-server), then pair again:\n");
        printPairing(data, opt);
        return 0;
    }

    // run
    std::string err;
    auto id = cw::server::loadOrCreate(data + "/server.json", &err);
    if (!id) {
        std::fprintf(stderr, "candlewick-server: %s\n", err.c_str());
        return 1;
    }
    json settings = loadSettings(data);
    const int port = opt.port > 0 ? opt.port : settings.value("port", 8443);
    const std::string bind = !opt.bind.empty() ? opt.bind : settings.value("bind", std::string());
    settings["port"] = port;
    settings["bind"] = bind;
    if (!opt.address.empty()) settings["address"] = opt.address;
    cw::writeFile(data + "/server_settings.json", settings.dump(1));

    struct sigaction sa {};
    sa.sa_handler = onSignal;
    sigaction(SIGTERM, &sa, nullptr);
    sigaction(SIGINT, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);

    cw::server::HttpsServer https;
    if (!https.init(id->certPem, id->keyPem, &err) || !https.listen(bind, port, &err)) {
        std::fprintf(stderr, "candlewick-server: %s\n", err.c_str());
        return 1;
    }
    cw::Engine::get().init(data, "server");
    cw::server::Server server(*id, data, args);
    server.start();

    // Can this machine reach Bybit? Some countries are refused by Bybit (and some VPS locations).
    std::thread([&server] {
        std::string url = cw::bybit::endpointsFor(cw::TradeEnv::Paper).marketRest + "/v5/market/time";
        cw::HttpResponse r = cw::httpRequest("GET", url, {}, {}, 15);
        std::string status;
        if (r.ok()) {
            status = "ok";
        } else if (r.status == 403 || r.status == 451) {
            status = "Bybit refused this server's location (HTTP " + std::to_string(r.status) +
                     "): pick a VPS in a country Bybit serves";
        } else {
            status = "cannot reach Bybit: " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error);
        }
        server.setExchangeStatus(status);
        if (status == "ok") cw::logInfo("server: Bybit is reachable from this server");
        else cw::logWarn("server: " + status);
        std::fprintf(stderr, "candlewick-server: exchange check: %s\n", status.c_str());
    }).detach();

    std::fprintf(stderr, "candlewick-server %s listening on port %d (data in %s).\nPair the app: candlewick-server pair%s\n",
                 cw::server::kServerVersion, port, data.c_str(), opt.data.empty() ? "" : (" --data " + data).c_str());
    https.serve([&server](const cw::server::Request& r) { return server.handle(r); }, g_quit);

    std::fprintf(stderr, "candlewick-server: stopping (trading resumes when it starts again)\n");
    server.stop();
    cw::Engine::get().shutdown();
    std::fflush(nullptr);
    std::_Exit(0);  // background threads (market data, the Lab) end with the process
}
