// A small HTTPS/1.1 server for the phone app: TLS (OpenSSL, the server's own
// pinned key), persistent connections (a TLS handshake is the slowest part on
// a slow mobile link, so one connection serves many requests), gzip for the
// answers, size limits and timeouts. One thread per connection: a VPS serves
// one person's phone or two, mostly waiting in long polls.
#pragma once

#include <atomic>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

struct ssl_ctx_st;

namespace cw::server {

struct Request {
    std::string method, path, peer;
    std::map<std::string, std::string> query;    // decoded
    std::map<std::string, std::string> headers;  // lower-case names
    std::string body;
    std::string header(const std::string& lowerName) const {
        auto it = headers.find(lowerName);
        return it == headers.end() ? std::string() : it->second;
    }
    std::string param(const std::string& name, const std::string& fallback = "") const {
        auto it = query.find(name);
        return it == query.end() ? fallback : it->second;
    }
};

struct Response {
    int status = 200;
    std::string type = "application/json";
    std::string body;
    std::vector<std::pair<std::string, std::string>> headers;
    bool close = false;             // end the connection after this answer
    std::function<void()> after;    // runs once the answer is sent (a restart, say)
};

using Handler = std::function<Response(const Request&)>;

class HttpsServer {
public:
    HttpsServer() = default;
    ~HttpsServer();
    HttpsServer(const HttpsServer&) = delete;
    HttpsServer& operator=(const HttpsServer&) = delete;

    bool init(const std::string& certPem, const std::string& keyPem, std::string* err);
    // "" or "::" listens on every address (IPv6 and IPv4 when the system allows both).
    bool listen(const std::string& bindAddr, int port, std::string* err);
    // Accepts connections until `quit` becomes true.
    void serve(const Handler& handler, const std::atomic<bool>& quit);

private:
    void connection(int fd, std::string peer, const Handler& handler);
    ssl_ctx_st* ctx_ = nullptr;
    int listenFd_ = -1;
    std::atomic<int> active_{0};
};

std::string gzip(const std::string& in);
std::string urlDecode(const std::string& s);

}  // namespace cw::server
