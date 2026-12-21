#include "net/ws_client.hpp"

#include <arpa/inet.h>
#include <curl/curl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <vector>

#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

// ---------------------------------------------------------------------------
// Protocol pieces
// ---------------------------------------------------------------------------
namespace ws {

namespace {
constexpr uint64_t kMaxFrame = 64ull << 20;  // Bybit's largest messages are a few hundred KB
}

bool parseUrl(const std::string& url, Url& u) {
    size_t p;
    if (url.rfind("wss://", 0) == 0) {
        u.tls = true;
        p = 6;
    } else if (url.rfind("ws://", 0) == 0) {
        u.tls = false;
        p = 5;
    } else {
        return false;
    }
    size_t slash = url.find_first_of("/?#", p);
    std::string auth = url.substr(p, slash == std::string::npos ? std::string::npos : slash - p);
    u.target = slash == std::string::npos ? "/" : url.substr(slash);
    if (size_t hash = u.target.find('#'); hash != std::string::npos) u.target.resize(hash);
    if (u.target.empty() || u.target[0] != '/') u.target = "/" + u.target;
    if (auth.find('@') != std::string::npos) return false;  // no user:password@ in stream addresses
    const int def = u.tls ? 443 : 80;
    u.port = def;
    std::string portText;
    if (!auth.empty() && auth[0] == '[') {
        size_t rb = auth.find(']');
        if (rb == std::string::npos) return false;
        u.host = auth.substr(1, rb - 1);
        if (rb + 1 < auth.size()) {
            if (auth[rb + 1] != ':') return false;
            portText = auth.substr(rb + 2);
        }
    } else {
        size_t c = auth.find(':');
        if (c != std::string::npos) {
            if (auth.find(':', c + 1) != std::string::npos) return false;  // a bare IPv6 address needs brackets
            u.host = auth.substr(0, c);
            portText = auth.substr(c + 1);
        } else {
            u.host = auth;
        }
    }
    if (!portText.empty() || (auth.size() && auth.back() == ':')) {
        if (portText.empty() || portText.size() > 5 ||
            !std::all_of(portText.begin(), portText.end(), [](char ch) { return ch >= '0' && ch <= '9'; }))
            return false;
        u.port = std::atoi(portText.c_str());
    }
    if (u.host.empty() || u.port <= 0 || u.port > 65535) return false;
    const bool v6 = u.host.find(':') != std::string::npos;
    u.hostHeader = (v6 ? "[" + u.host + "]" : u.host) + (u.port != def ? ":" + std::to_string(u.port) : "");
    return true;
}

std::string base64(const unsigned char* data, size_t n) {
    std::string out(4 * ((n + 2) / 3) + 1, '\0');
    int len = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), data, static_cast<int>(n));
    out.resize(len > 0 ? static_cast<size_t>(len) : 0);
    return out;
}

std::string acceptKey(const std::string& key) {
    const std::string in = key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    unsigned char md[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    if (EVP_Digest(in.data(), in.size(), md, &n, EVP_sha1(), nullptr) != 1) return {};
    return base64(md, n);
}

std::string encodeFrame(int opcode, std::string_view payload, uint32_t maskKey, bool fin) {
    std::string f;
    const uint64_t n = payload.size();
    f.reserve(payload.size() + 14);
    f.push_back(static_cast<char>((fin ? 0x80 : 0x00) | (opcode & 0x0F)));
    if (n < 126) {
        f.push_back(static_cast<char>(0x80 | n));
    } else if (n <= 0xFFFF) {
        f.push_back(static_cast<char>(0x80 | 126));
        f.push_back(static_cast<char>((n >> 8) & 0xFF));
        f.push_back(static_cast<char>(n & 0xFF));
    } else {
        f.push_back(static_cast<char>(0x80 | 127));
        for (int i = 7; i >= 0; --i) f.push_back(static_cast<char>((n >> (8 * i)) & 0xFF));
    }
    const unsigned char mask[4] = {static_cast<unsigned char>(maskKey >> 24), static_cast<unsigned char>(maskKey >> 16),
                                   static_cast<unsigned char>(maskKey >> 8), static_cast<unsigned char>(maskKey)};
    f.append(reinterpret_cast<const char*>(mask), 4);
    for (size_t i = 0; i < payload.size(); ++i)
        f.push_back(static_cast<char>(static_cast<unsigned char>(payload[i]) ^ mask[i & 3]));
    return f;
}

void FrameReader::feed(const char* data, size_t n) {
    if (pos_ > 0) {
        buf_.erase(0, pos_);
        pos_ = 0;
    }
    buf_.append(data, n);
}

int FrameReader::next(Frame& f) {
    const size_t avail = buf_.size() - pos_;
    if (avail < 2) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(buf_.data() + pos_);
    if (p[0] & 0x70) return -1;  // reserved bits: no extension was agreed
    const bool fin = p[0] & 0x80;
    const int op = p[0] & 0x0F;
    if ((op > 2 && op < 8) || op > 10) return -1;
    const bool masked = p[1] & 0x80;
    uint64_t len = p[1] & 0x7F;
    size_t hdr = 2;
    if (len == 126) {
        if (avail < 4) return 0;
        len = (static_cast<uint64_t>(p[2]) << 8) | p[3];
        hdr = 4;
    } else if (len == 127) {
        if (avail < 10) return 0;
        len = 0;
        for (int i = 0; i < 8; ++i) len = (len << 8) | p[2 + i];
        hdr = 10;
    }
    if (op >= 8 && (len > 125 || !fin)) return -1;  // control frames are short and never split
    if (len > kMaxFrame) return -1;
    const size_t maskAt = hdr;
    if (masked) hdr += 4;
    if (avail < hdr + len) return 0;
    f.fin = fin;
    f.opcode = op;
    f.payload.assign(buf_.data() + pos_ + hdr, static_cast<size_t>(len));
    if (masked)
        for (size_t i = 0; i < f.payload.size(); ++i)
            f.payload[i] = static_cast<char>(static_cast<unsigned char>(f.payload[i]) ^ p[maskAt + (i & 3)]);
    pos_ += hdr + static_cast<size_t>(len);
    return 1;
}

}  // namespace ws

// ---------------------------------------------------------------------------
// Connections
// ---------------------------------------------------------------------------
namespace {

constexpr size_t kMaxMessage = 64u << 20;

// One open WebSocket connection.
class Conn {
public:
    virtual ~Conn() = default;
    virtual bool sendText(const std::string& text) = 0;
    // Delivers every complete message that has arrived, waiting up to `waitMs`
    // for data. Returns -1 when the connection is gone, 1 when anything at all
    // was heard (pings included), 0 otherwise.
    virtual int read(int waitMs, const WsClient::MessageFn& onMessage) = 0;
};

// --- libcurl ---------------------------------------------------------------
// curl_ws_* came in libcurl 7.86; older ones (Ubuntu 22.04 has 7.81) use the built-in client.
#if LIBCURL_VERSION_NUM >= 0x075600

bool curlSpeaksWebSocket() {
    static const bool yes = [] {
        const curl_version_info_data* v = curl_version_info(CURLVERSION_NOW);
        if (!v || !v->protocols) return false;
        for (const char* const* p = v->protocols; *p; ++p)
            if (std::strcmp(*p, "wss") == 0) return true;
        return false;
    }();
    return yes;
}

class CurlConn final : public Conn {
public:
    static std::unique_ptr<Conn> open(const std::string& url, std::string* err) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            *err = "curl could not start";
            return nullptr;
        }
        curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
        curl_easy_setopt(curl, CURLOPT_CONNECT_ONLY, 2L);  // 2 = WebSocket upgrade
        curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 10L);
        curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(curl, CURLOPT_USERAGENT, "candlewick/0.1");
        CURLcode rc = curl_easy_perform(curl);
        if (rc != CURLE_OK) {
            *err = curl_easy_strerror(rc);
            curl_easy_cleanup(curl);
            return nullptr;
        }
        auto c = std::unique_ptr<CurlConn>(new CurlConn(curl));
        curl_easy_getinfo(curl, CURLINFO_ACTIVESOCKET, &c->sock_);
        return c;
    }
    ~CurlConn() override { curl_easy_cleanup(curl_); }

    bool sendText(const std::string& text) override {
        size_t offset = 0;
        double deadline = monoSeconds() + 5.0;
        while (offset < text.size()) {
            size_t sent = 0;
            CURLcode rc = curl_ws_send(curl_, text.data() + offset, text.size() - offset, &sent, 0, CURLWS_TEXT);
            offset += sent;
            if (rc == CURLE_OK) continue;
            if (rc != CURLE_AGAIN || monoSeconds() > deadline) return false;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return true;
    }

    int read(int waitMs, const WsClient::MessageFn& onMessage) override {
        bool heard = false;
        for (int round = 0; round < 2; ++round) {
            for (;;) {
                size_t rlen = 0;
                const curl_ws_frame* meta = nullptr;
                CURLcode rc = curl_ws_recv(curl_, buf_.data(), buf_.size(), &rlen, &meta);
                if (rc == CURLE_AGAIN) break;
                if (rc != CURLE_OK || !meta) return -1;
                heard = true;
                if (meta->flags & CURLWS_CLOSE) return -1;
                if (meta->flags & (CURLWS_PING | CURLWS_PONG)) continue;  // curl answers pings itself
                message_.append(buf_.data(), rlen);
                if (message_.size() > kMaxMessage) return -1;
                if (meta->bytesleft == 0 && !(meta->flags & CURLWS_CONT)) {
                    if (onMessage) onMessage(message_);
                    message_.clear();
                }
            }
            if (heard || round == 1 || waitMs <= 0 || sock_ == CURL_SOCKET_BAD) break;
            pollfd pfd{sock_, POLLIN, 0};
            ::poll(&pfd, 1, waitMs);
        }
        return heard ? 1 : 0;
    }

private:
    explicit CurlConn(CURL* c) : curl_(c), buf_(256 * 1024) {}
    CURL* curl_;
    curl_socket_t sock_ = CURL_SOCKET_BAD;
    std::vector<char> buf_;
    std::string message_;
};

#else

bool curlSpeaksWebSocket() { return false; }

struct CurlConn {
    static std::unique_ptr<Conn> open(const std::string&, std::string* err) {
        *err = "this libcurl has no WebSocket support";
        return nullptr;
    }
};

#endif

// --- built in (plain TCP or OpenSSL) ----------------------------------------

std::string lower(std::string s) {
    for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string trimmed(const std::string& s) {
    size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return {};
    size_t b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

bool isIpLiteral(const std::string& host) {
    unsigned char buf[sizeof(in6_addr)];
    return inet_pton(AF_INET, host.c_str(), buf) == 1 || inet_pton(AF_INET6, host.c_str(), buf) == 1;
}

int msLeft(double deadline) { return std::max(0, static_cast<int>((deadline - monoSeconds()) * 1000.0)); }

int connectTcp(const std::string& host, int port, double deadline, std::string* err) {
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    int rc = ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res);
    if (rc != 0) {
        *err = "cannot find " + host + ": " + gai_strerror(rc);
        return -1;
    }
    int fd = -1;
    std::string last = "no address";
    for (addrinfo* ai = res; ai && fd < 0; ai = ai->ai_next) {
        int s = ::socket(ai->ai_family, ai->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, ai->ai_protocol);
        if (s < 0) {
            last = std::strerror(errno);
            continue;
        }
        if (::connect(s, ai->ai_addr, ai->ai_addrlen) != 0) {
            if (errno != EINPROGRESS) {
                last = std::strerror(errno);
                ::close(s);
                continue;
            }
            pollfd pfd{s, POLLOUT, 0};
            if (::poll(&pfd, 1, msLeft(deadline)) <= 0) {
                last = "timed out";
                ::close(s);
                continue;
            }
            int soerr = 0;
            socklen_t sl = sizeof soerr;
            ::getsockopt(s, SOL_SOCKET, SO_ERROR, &soerr, &sl);
            if (soerr != 0) {
                last = std::strerror(soerr);
                ::close(s);
                continue;
            }
        }
        fd = s;
    }
    ::freeaddrinfo(res);
    if (fd < 0) {
        *err = "cannot connect to " + host + ":" + std::to_string(port) + ": " + last;
        return -1;
    }
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    return fd;
}

class NativeConn final : public Conn {
public:
    static std::unique_ptr<Conn> open(const std::string& url, std::string* err) {
        ws::Url u;
        if (!ws::parseUrl(url, u)) {
            *err = "bad stream address " + url;
            return nullptr;
        }
        const double deadline = monoSeconds() + 15.0;
        int fd = connectTcp(u.host, u.port, deadline, err);
        if (fd < 0) return nullptr;
        auto c = std::unique_ptr<NativeConn>(new NativeConn(fd));
        if (u.tls && !c->startTls(u.host, deadline, err)) return nullptr;
        if (!c->handshake(u, deadline, err)) return nullptr;
        c->open_ = true;
        return c;
    }

    ~NativeConn() override {
        if (open_) {
            // A polite goodbye (1000 = normal closure); the answer is not awaited.
            sendFrame(8, std::string("\x03\xE8", 2), monoSeconds() + 0.5);
        }
        if (ssl_) {
            ERR_clear_error();
            SSL_shutdown(ssl_);
            SSL_free(ssl_);
        }
        if (ctx_) SSL_CTX_free(ctx_);
        if (fd_ >= 0) ::close(fd_);
        ERR_clear_error();
    }

    bool sendText(const std::string& text) override { return sendFrame(1, text, monoSeconds() + 5.0); }

    int read(int waitMs, const WsClient::MessageFn& onMessage) override {
        bool heard = false;
        char tmp[64 * 1024];
        for (int round = 0; round < 2; ++round) {
            for (;;) {
                int n = ioRead(tmp, sizeof tmp);
                if (n < 0) return fail();
                if (n == 0) break;
                reader_.feed(tmp, static_cast<size_t>(n));
                heard = true;
            }
            ws::Frame f;
            int r;
            while ((r = reader_.next(f)) == 1) {
                switch (f.opcode) {
                    case 0:  // continuation
                        if (!inMessage_) return fail();
                        message_ += f.payload;
                        break;
                    case 1:
                    case 2:
                        if (inMessage_) return fail();
                        message_ = std::move(f.payload);
                        inMessage_ = true;
                        break;
                    case 8: {  // close: answer with the same code and stop
                        std::string code = f.payload.substr(0, std::min<size_t>(2, f.payload.size()));
                        open_ = false;
                        sendFrame(8, code, monoSeconds() + 0.5);
                        return -1;
                    }
                    case 9:  // ping
                        if (!sendFrame(10, f.payload, monoSeconds() + 5.0)) return fail();
                        break;
                    default:  // pong
                        break;
                }
                if (message_.size() > kMaxMessage) return fail();
                if (f.opcode <= 2 && f.fin) {
                    if (onMessage) onMessage(message_);
                    message_.clear();
                    inMessage_ = false;
                }
            }
            if (r < 0) return fail();
            if (heard || round == 1 || waitMs <= 0) break;
            pollfd pfd{fd_, POLLIN, 0};
            ::poll(&pfd, 1, waitMs);
        }
        return heard ? 1 : 0;
    }

private:
    explicit NativeConn(int fd) : fd_(fd) {}

    int fail() {
        open_ = false;
        return -1;
    }

    bool startTls(const std::string& host, double deadline, std::string* err) {
        ctx_ = SSL_CTX_new(TLS_client_method());
        if (!ctx_) {
            *err = "TLS could not start";
            return false;
        }
        SSL_CTX_set_min_proto_version(ctx_, TLS1_2_VERSION);
        SSL_CTX_set_default_verify_paths(ctx_);  // the system's certificate store (SSL_CERT_FILE overrides)
        SSL_CTX_set_verify(ctx_, SSL_VERIFY_PEER, nullptr);
        ssl_ = SSL_new(ctx_);
        if (!ssl_ || SSL_set_fd(ssl_, fd_) != 1) {
            *err = "TLS could not start";
            return false;
        }
        SSL_set_mode(ssl_, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
        if (isIpLiteral(host)) {
            X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl_), host.c_str());
        } else {
            SSL_set_tlsext_host_name(ssl_, host.c_str());
            SSL_set1_host(ssl_, host.c_str());
        }
        for (;;) {
            ERR_clear_error();
            int rc = SSL_connect(ssl_);
            if (rc == 1) return true;
            int e = SSL_get_error(ssl_, rc);
            short want;
            if (e == SSL_ERROR_WANT_READ) {
                want = POLLIN;
            } else if (e == SSL_ERROR_WANT_WRITE) {
                want = POLLOUT;
            } else {
                long v = SSL_get_verify_result(ssl_);
                if (v != X509_V_OK) {
                    *err = std::string("the stream's certificate is not trusted: ") + X509_verify_cert_error_string(v);
                } else {
                    unsigned long code = ERR_get_error();
                    char buf[256] = "the connection closed";
                    if (code) ERR_error_string_n(code, buf, sizeof buf);
                    *err = std::string("TLS handshake failed: ") + buf;
                }
                return false;
            }
            int left = msLeft(deadline);
            if (left <= 0) {
                *err = "TLS handshake timed out";
                return false;
            }
            pollfd pfd{fd_, want, 0};
            ::poll(&pfd, 1, left);
        }
    }

    bool handshake(const ws::Url& u, double deadline, std::string* err) {
        unsigned char nonce[16];
        if (RAND_bytes(nonce, sizeof nonce) != 1) {
            *err = "no random numbers";
            return false;
        }
        const std::string key = ws::base64(nonce, sizeof nonce);
        const std::string req = "GET " + u.target + " HTTP/1.1\r\nHost: " + u.hostHeader +
                                "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: " + key +
                                "\r\nSec-WebSocket-Version: 13\r\nUser-Agent: candlewick/0.1\r\n\r\n";
        if (!writeAll(req, deadline)) {
            *err = "the upgrade request could not be sent";
            return false;
        }
        std::string head;
        size_t end = std::string::npos;
        char tmp[4096];
        while (end == std::string::npos) {
            int n = ioRead(tmp, sizeof tmp);
            if (n < 0) {
                *err = "the connection closed during the upgrade";
                return false;
            }
            if (n > 0) {
                head.append(tmp, static_cast<size_t>(n));
                end = head.find("\r\n\r\n");
                if (end == std::string::npos && head.size() > 16384) {
                    *err = "the upgrade answer is too long";
                    return false;
                }
                continue;
            }
            int left = msLeft(deadline);
            if (left <= 0) {
                *err = "no answer to the upgrade request";
                return false;
            }
            pollfd pfd{fd_, POLLIN, 0};
            ::poll(&pfd, 1, left);
        }
        const size_t eol = head.find("\r\n");
        const std::string status = head.substr(0, eol);
        if (status.size() < 12 || status.compare(0, 5, "HTTP/") != 0 || status.compare(9, 3, "101") != 0) {
            *err = "the stream refused the connection (" + status + ")";
            return false;
        }
        const std::string want = ws::acceptKey(key);
        bool accepted = false, upgraded = false;
        size_t pos = eol + 2;
        while (pos < end) {
            size_t next = head.find("\r\n", pos);
            const std::string line = head.substr(pos, next - pos);
            pos = next + 2;
            size_t colon = line.find(':');
            if (colon == std::string::npos) continue;
            const std::string name = lower(trimmed(line.substr(0, colon)));
            const std::string value = trimmed(line.substr(colon + 1));
            if (name == "sec-websocket-accept") accepted = value == want;
            if (name == "upgrade") upgraded = lower(value) == "websocket";
        }
        if (!accepted || !upgraded) {
            *err = "the stream's upgrade answer is not a WebSocket one";
            return false;
        }
        reader_.feed(head.data() + end + 4, head.size() - end - 4);
        return true;
    }

    bool sendFrame(int opcode, std::string_view payload, double deadline) {
        uint32_t mask = 0;
        if (RAND_bytes(reinterpret_cast<unsigned char*>(&mask), sizeof mask) != 1)
            mask = static_cast<uint32_t>(std::time(nullptr) * 2654435761u);
        return writeAll(ws::encodeFrame(opcode, payload, mask), deadline);
    }

    // >0 bytes read, 0 nothing ready now, -1 the connection is gone.
    int ioRead(char* buf, size_t len) {
        if (ssl_) {
            ERR_clear_error();
            int n = SSL_read(ssl_, buf, static_cast<int>(len));
            if (n > 0) return n;
            int e = SSL_get_error(ssl_, n);
            if (e == SSL_ERROR_WANT_READ || e == SSL_ERROR_WANT_WRITE) return 0;
            ERR_clear_error();
            return -1;
        }
        for (;;) {
            ssize_t n = ::recv(fd_, buf, len, 0);
            if (n > 0) return static_cast<int>(n);
            if (n == 0) return -1;
            if (errno == EINTR) continue;
            return errno == EAGAIN || errno == EWOULDBLOCK ? 0 : -1;
        }
    }

    bool writeAll(std::string_view data, double deadline) {
        size_t off = 0;
        while (off < data.size()) {
            size_t n = 0;
            short want = POLLOUT;
            const size_t chunk = std::min<size_t>(data.size() - off, 1u << 20);
            if (ssl_) {
                ERR_clear_error();
                int rc = SSL_write(ssl_, data.data() + off, static_cast<int>(chunk));
                if (rc > 0) {
                    n = static_cast<size_t>(rc);
                } else {
                    int e = SSL_get_error(ssl_, rc);
                    if (e == SSL_ERROR_WANT_READ) want = POLLIN;
                    else if (e != SSL_ERROR_WANT_WRITE) return false;
                }
            } else {
                ssize_t rc = ::send(fd_, data.data() + off, chunk, MSG_NOSIGNAL);
                if (rc >= 0) n = static_cast<size_t>(rc);
                else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
            }
            off += n;
            if (off < data.size() && n == 0) {
                int left = msLeft(deadline);
                if (left <= 0) return false;
                pollfd pfd{fd_, want, 0};
                ::poll(&pfd, 1, left);
            }
        }
        return true;
    }

    int fd_ = -1;
    SSL_CTX* ctx_ = nullptr;
    SSL* ssl_ = nullptr;
    bool open_ = false;
    ws::FrameReader reader_;
    std::string message_;
    bool inMessage_ = false;
};

bool useCurl() {
    const char* pick = std::getenv("CANDLEWICK_WS");
    if (pick && std::strcmp(pick, "native") == 0) return false;
    if (pick && std::strcmp(pick, "curl") == 0) return true;
    return curlSpeaksWebSocket();
}

std::string topicOp(const char* op, const std::vector<std::string>& topics) {
    std::string s = std::string("{\"op\":\"") + op + "\",\"args\":[";
    for (size_t i = 0; i < topics.size(); ++i) {
        if (i) s += ',';
        s += '"' + topics[i] + '"';
    }
    s += "]}";
    return s;
}

// Bybit accepts at most 10 topics per request on some streams.
bool sendOps(Conn& conn, const char* op, const std::vector<std::string>& topics) {
    for (size_t i = 0; i < topics.size(); i += 10) {
        std::vector<std::string> chunk(topics.begin() + i, topics.begin() + std::min(topics.size(), i + 10));
        if (!conn.sendText(topicOp(op, chunk))) return false;
    }
    return true;
}

}  // namespace

WsClient::~WsClient() { stop(); }

void WsClient::start(const std::string& url, MessageFn onMessage, StatusFn onStatus) {
    stop();
    stop_ = false;
    onMessage_ = std::move(onMessage);
    onStatus_ = std::move(onStatus);
    thread_ = std::thread([this, url] { run(url); });
}

void WsClient::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    connected_ = false;
}

void WsClient::setTopics(const std::set<std::string>& topics) {
    std::lock_guard lock(topicsMu_);
    wanted_ = topics;
}

void WsClient::run(std::string url) {
    // OpenSSL writes with write(2): a write to a connection the other side has
    // closed must fail here, not end the process with SIGPIPE.
    sigset_t pipeSet;
    sigemptyset(&pipeSet);
    sigaddset(&pipeSet, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &pipeSet, nullptr);

    double backoff = 1.0;
    auto sleepInterruptible = [this](double seconds) {
        double until = monoSeconds() + seconds;
        while (!stop_ && monoSeconds() < until) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    };
    bool saidHow = false;

    while (!stop_) {
        std::string err;
        const bool viaCurl = useCurl();
        std::unique_ptr<Conn> conn = viaCurl ? CurlConn::open(url, &err) : NativeConn::open(url, &err);
        if (!conn) {
            if (onStatus_) onStatus_(false, "connect failed: " + err);
            sleepInterruptible(backoff);
            backoff = std::min(backoff * 2, 30.0);
            continue;
        }
        if (!saidHow && !viaCurl) {
            logInfo("market stream: using the built-in WebSocket client (this libcurl has no WebSocket support)");
            saidHow = true;
        }

        connected_ = true;
        backoff = 1.0;
        if (onStatus_) onStatus_(true, "connected");

        std::set<std::string> active;
        double lastPing = monoSeconds();
        double lastRecv = monoSeconds();
        bool alive = true;

        while (alive && !stop_) {
            // Reconcile subscriptions with what the app wants.
            std::set<std::string> wanted;
            {
                std::lock_guard lock(topicsMu_);
                wanted = wanted_;
            }
            if (wanted != active) {
                std::vector<std::string> add, remove;
                for (const auto& t : wanted)
                    if (!active.count(t)) add.push_back(t);
                for (const auto& t : active)
                    if (!wanted.count(t)) remove.push_back(t);
                if (!remove.empty() && !sendOps(*conn, "unsubscribe", remove)) alive = false;
                if (!add.empty() && !sendOps(*conn, "subscribe", add)) alive = false;
                active = wanted;
            }

            if (alive && monoSeconds() - lastPing > 20.0) {
                if (!conn->sendText("{\"op\":\"ping\"}")) alive = false;
                lastPing = monoSeconds();
            }
            if (!alive) break;

            int r = conn->read(200, onMessage_);
            if (r < 0) break;
            if (r > 0) lastRecv = monoSeconds();
            if (monoSeconds() - lastRecv > 60.0) break;  // nothing heard (not even a pong) for a minute
        }

        connected_ = false;
        conn.reset();
        if (!stop_) {
            if (onStatus_) onStatus_(false, "disconnected, reconnecting");
            sleepInterruptible(backoff);
            backoff = std::min(backoff * 2, 30.0);
        }
    }
}

}  // namespace cw
