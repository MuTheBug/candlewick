#include "server/https.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <zlib.h>

#include <algorithm>
#include <cstring>
#include <thread>

#include "core/log.hpp"

namespace cw::server {

namespace {

constexpr int kMaxConnections = 64;
constexpr size_t kMaxHeader = 16 * 1024;
constexpr size_t kMaxBody = 16 * 1024 * 1024;  // a phone's whole setup, with room to spare
constexpr int kHandshakeSeconds = 30;          // slow links need a while
constexpr int kIdleSeconds = 90;               // longer than the phone's long polls

void setTimeout(int fd, int optName, int seconds) {
    timeval tv{};
    tv.tv_sec = seconds;
    ::setsockopt(fd, SOL_SOCKET, optName, &tv, sizeof tv);
}

const char* reason(int status) {
    switch (status) {
        case 200: return "OK";
        case 204: return "No Content";
        case 400: return "Bad Request";
        case 401: return "Unauthorized";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 409: return "Conflict";
        case 413: return "Payload Too Large";
        case 429: return "Too Many Requests";
        case 431: return "Request Header Fields Too Large";
        case 500: return "Internal Server Error";
        case 503: return "Service Unavailable";
    }
    return "Status";
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t\r");
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

bool writeAll(SSL* ssl, const std::string& data) {
    size_t off = 0;
    while (off < data.size()) {
        int n = SSL_write(ssl, data.data() + off, static_cast<int>(std::min<size_t>(data.size() - off, 1 << 20)));
        if (n <= 0) return false;
        off += static_cast<size_t>(n);
    }
    return true;
}

}  // namespace

std::string urlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
            std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else if (s[i] == '+') {
            out += ' ';
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string gzip(const std::string& in) {
    z_stream zs{};
    if (deflateInit2(&zs, 6, Z_DEFLATED, 15 + 16, 8, Z_DEFAULT_STRATEGY) != Z_OK) return "";
    std::string out;
    out.resize(deflateBound(&zs, static_cast<uLong>(in.size())) + 32);
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(in.data()));
    zs.avail_in = static_cast<uInt>(in.size());
    zs.next_out = reinterpret_cast<Bytef*>(out.data());
    zs.avail_out = static_cast<uInt>(out.size());
    int rc = deflate(&zs, Z_FINISH);
    size_t n = zs.total_out;
    deflateEnd(&zs);
    if (rc != Z_STREAM_END) return "";
    out.resize(n);
    return out;
}

HttpsServer::~HttpsServer() {
    if (listenFd_ >= 0) ::close(listenFd_);
    if (ctx_) SSL_CTX_free(ctx_);
}

bool HttpsServer::init(const std::string& certPem, const std::string& keyPem, std::string* err) {
    ctx_ = SSL_CTX_new(TLS_server_method());
    if (!ctx_) {
        if (err) *err = "OpenSSL could not start";
        return false;
    }
    SSL_CTX_set_min_proto_version(ctx_, TLS1_2_VERSION);
    SSL_CTX_set_options(ctx_, SSL_OP_NO_RENEGOTIATION | SSL_OP_CIPHER_SERVER_PREFERENCE);
    static const unsigned char sid[] = "candlewick";
    SSL_CTX_set_session_id_context(ctx_, sid, sizeof sid - 1);  // resumed sessions: a cheaper reconnect
    BIO* cb = BIO_new_mem_buf(certPem.data(), static_cast<int>(certPem.size()));
    BIO* kb = BIO_new_mem_buf(keyPem.data(), static_cast<int>(keyPem.size()));
    X509* cert = cb ? PEM_read_bio_X509(cb, nullptr, nullptr, nullptr) : nullptr;
    EVP_PKEY* key = kb ? PEM_read_bio_PrivateKey(kb, nullptr, nullptr, nullptr) : nullptr;
    bool ok = cert && key && SSL_CTX_use_certificate(ctx_, cert) == 1 && SSL_CTX_use_PrivateKey(ctx_, key) == 1 &&
              SSL_CTX_check_private_key(ctx_) == 1;
    if (cert) X509_free(cert);
    if (key) EVP_PKEY_free(key);
    if (cb) BIO_free(cb);
    if (kb) BIO_free(kb);
    if (!ok && err) *err = "the server's certificate or key is not usable";
    return ok;
}

bool HttpsServer::listen(const std::string& bindAddr, int port, std::string* err) {
    auto fail = [&](const std::string& why) {
        if (err) *err = why + ": " + std::strerror(errno);
        if (listenFd_ >= 0) ::close(listenFd_);
        listenFd_ = -1;
        return false;
    };
    const bool any = bindAddr.empty() || bindAddr == "::" || bindAddr == "0.0.0.0";
    const bool v4 = bindAddr == "0.0.0.0" || (!any && bindAddr.find(':') == std::string::npos);
    if (!v4) {
        listenFd_ = ::socket(AF_INET6, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (listenFd_ >= 0) {
            int one = 1, zero = 0;
            ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
            ::setsockopt(listenFd_, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof zero);
            sockaddr_in6 a{};
            a.sin6_family = AF_INET6;
            a.sin6_port = htons(static_cast<uint16_t>(port));
            a.sin6_addr = in6addr_any;
            if (!any && inet_pton(AF_INET6, bindAddr.c_str(), &a.sin6_addr) != 1) return fail("bad address " + bindAddr);
            if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0 && ::listen(listenFd_, 64) == 0) return true;
            ::close(listenFd_);
            listenFd_ = -1;
            if (!any) return fail("cannot listen on [" + bindAddr + "]:" + std::to_string(port));
        }
        // No IPv6 on this machine: IPv4 only.
    }
    listenFd_ = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (listenFd_ < 0) return fail("cannot open a socket");
    int one = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(port));
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!any && bindAddr != "0.0.0.0" && inet_pton(AF_INET, bindAddr.c_str(), &a.sin_addr) != 1) return fail("bad address " + bindAddr);
    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) return fail("cannot listen on port " + std::to_string(port));
    if (::listen(listenFd_, 64) != 0) return fail("cannot listen");
    return true;
}

void HttpsServer::serve(const Handler& handler, const std::atomic<bool>& quit) {
    while (!quit.load()) {
        pollfd p{listenFd_, POLLIN, 0};
        if (::poll(&p, 1, 500) <= 0) continue;
        sockaddr_storage ss{};
        socklen_t len = sizeof ss;
        int fd = ::accept4(listenFd_, reinterpret_cast<sockaddr*>(&ss), &len, SOCK_CLOEXEC);
        if (fd < 0) continue;
        if (active_.load() >= kMaxConnections) {
            ::close(fd);
            continue;
        }
        char host[INET6_ADDRSTRLEN] = "?";
        if (ss.ss_family == AF_INET6) {
            auto* a = reinterpret_cast<sockaddr_in6*>(&ss);
            inet_ntop(AF_INET6, &a->sin6_addr, host, sizeof host);
        } else if (ss.ss_family == AF_INET) {
            auto* a = reinterpret_cast<sockaddr_in*>(&ss);
            inet_ntop(AF_INET, &a->sin_addr, host, sizeof host);
        }
        std::string peer = host;
        if (peer.rfind("::ffff:", 0) == 0) peer = peer.substr(7);  // IPv4 seen through an IPv6 socket
        ++active_;
        std::thread([this, fd, peer, handler] {
            connection(fd, peer, handler);
            --active_;
        }).detach();
    }
}

void HttpsServer::connection(int fd, std::string peer, const Handler& handler) {
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    ::setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &one, sizeof one);
    setTimeout(fd, SO_RCVTIMEO, kHandshakeSeconds);
    setTimeout(fd, SO_SNDTIMEO, 120);
    SSL* ssl = SSL_new(ctx_);
    if (!ssl) {
        ::close(fd);
        return;
    }
    SSL_set_fd(ssl, fd);
    if (SSL_accept(ssl) != 1) {
        ERR_clear_error();
        SSL_free(ssl);
        ::close(fd);
        return;
    }
    setTimeout(fd, SO_RCVTIMEO, kIdleSeconds);
    std::string buf;
    char tmp[16384];
    for (;;) {
        size_t end;
        bool closed = false;
        while ((end = buf.find("\r\n\r\n")) == std::string::npos) {
            if (buf.size() > kMaxHeader) {
                writeAll(ssl, "HTTP/1.1 431 Request Header Fields Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
                closed = true;
                break;
            }
            int n = SSL_read(ssl, tmp, sizeof tmp);
            if (n <= 0) {
                closed = true;
                break;
            }
            buf.append(tmp, static_cast<size_t>(n));
        }
        if (closed) break;

        Request req;
        req.peer = peer;
        std::string head = buf.substr(0, end);
        buf.erase(0, end + 4);
        size_t lineEnd = head.find("\r\n");
        std::string first = head.substr(0, lineEnd);
        size_t s1 = first.find(' '), s2 = first.rfind(' ');
        if (s1 == std::string::npos || s2 == s1) break;
        req.method = first.substr(0, s1);
        std::string target = first.substr(s1 + 1, s2 - s1 - 1);
        const bool http10 = first.substr(s2 + 1) == "HTTP/1.0";
        size_t q = target.find('?');
        req.path = urlDecode(target.substr(0, q));
        if (q != std::string::npos) {
            std::string qs = target.substr(q + 1);
            size_t pos = 0;
            while (pos <= qs.size()) {
                size_t amp = qs.find('&', pos);
                std::string part = qs.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
                size_t eq = part.find('=');
                if (!part.empty()) req.query[urlDecode(part.substr(0, eq))] = eq == std::string::npos ? "" : urlDecode(part.substr(eq + 1));
                if (amp == std::string::npos) break;
                pos = amp + 1;
            }
        }
        size_t pos = lineEnd == std::string::npos ? head.size() : lineEnd + 2;
        while (pos < head.size()) {
            size_t e = head.find("\r\n", pos);
            std::string line = head.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
            size_t c = line.find(':');
            if (c != std::string::npos) req.headers[lower(trimmed(line.substr(0, c)))] = trimmed(line.substr(c + 1));
            if (e == std::string::npos) break;
            pos = e + 2;
        }
        if (!req.header("transfer-encoding").empty()) {
            writeAll(ssl, "HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            break;
        }
        size_t length = 0;
        if (std::string cl = req.header("content-length"); !cl.empty()) {
            try {
                length = static_cast<size_t>(std::stoull(cl));
            } catch (...) {
                break;
            }
        }
        if (length > kMaxBody) {
            writeAll(ssl, "HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            break;
        }
        while (buf.size() < length) {
            int n = SSL_read(ssl, tmp, sizeof tmp);
            if (n <= 0) {
                closed = true;
                break;
            }
            buf.append(tmp, static_cast<size_t>(n));
        }
        if (closed) break;
        req.body = buf.substr(0, length);
        buf.erase(0, length);

        Response res;
        try {
            res = handler(req);
        } catch (const std::exception& e) {
            logError(std::string("server: ") + e.what());
            res = Response{};
            res.status = 500;
            res.body = R"({"error":"the server failed on this request"})";
        }
        std::string body = res.body;
        bool zipped = false;
        if (body.size() > 600 && req.header("accept-encoding").find("gzip") != std::string::npos) {
            std::string z = gzip(body);
            if (!z.empty() && z.size() < body.size()) {
                body.swap(z);
                zipped = true;
            }
        }
        const bool close = res.close || http10 || lower(req.header("connection")) == "close";
        std::string out = "HTTP/1.1 " + std::to_string(res.status) + " " + reason(res.status) + "\r\n";
        out += "Content-Type: " + res.type + "\r\n";
        out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
        if (zipped) out += "Content-Encoding: gzip\r\n";
        out += "Cache-Control: no-store\r\n";
        for (const auto& [k, v] : res.headers) out += k + ": " + v + "\r\n";
        out += close ? "Connection: close\r\n\r\n" : "Connection: keep-alive\r\n\r\n";
        out += body;
        bool sent = writeAll(ssl, out);
        if (res.after) res.after();
        if (!sent || close) break;
    }
    SSL_shutdown(ssl);
    SSL_free(ssl);
    ::close(fd);
}

}  // namespace cw::server
