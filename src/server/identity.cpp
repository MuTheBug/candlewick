#include "server/identity.hpp"

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <ctime>
#include <memory>
#include <nlohmann/json.hpp>

#include "core/util.hpp"

namespace cw::server {

namespace {

template <typename T, void (*F)(T*)>
struct Free {
    void operator()(T* p) const { F(p); }
};
using PkeyPtr = std::unique_ptr<EVP_PKEY, Free<EVP_PKEY, EVP_PKEY_free>>;
using X509Ptr = std::unique_ptr<X509, Free<X509, X509_free>>;
using BioPtr = std::unique_ptr<BIO, Free<BIO, BIO_free_all>>;

std::string bioText(BIO* b) {
    char* data = nullptr;
    long n = BIO_get_mem_data(b, &data);
    return n > 0 && data ? std::string(data, static_cast<size_t>(n)) : std::string();
}

std::string spkiPin(EVP_PKEY* key) {
    unsigned char* der = nullptr;
    int n = i2d_PUBKEY(key, &der);
    if (n <= 0 || !der) return "";
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256(der, static_cast<size_t>(n), hash);
    OPENSSL_free(der);
    return base64url(hash, sizeof hash);
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

}  // namespace

std::string base64url(const unsigned char* data, size_t n) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    size_t i = 0;
    for (; i + 2 < n; i += 3) {
        unsigned v = (data[i] << 16) | (data[i + 1] << 8) | data[i + 2];
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
        out += tbl[v & 63];
    }
    if (i + 1 == n) {
        unsigned v = data[i] << 16;
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
    } else if (i + 2 == n) {
        unsigned v = (data[i] << 16) | (data[i + 1] << 8);
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += tbl[(v >> 6) & 63];
    }
    return out;  // no padding
}

std::string randomToken(size_t bytes) {
    std::string buf(bytes, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char*>(buf.data()), static_cast<int>(bytes)) != 1) return "";
    return base64url(reinterpret_cast<const unsigned char*>(buf.data()), bytes);
}

std::optional<Identity> makeIdentity(std::string* err) {
    auto fail = [&](const char* why) -> std::optional<Identity> {
        if (err) *err = why;
        return std::nullopt;
    };
    PkeyPtr key(EVP_EC_gen("P-256"));
    if (!key) return fail("could not make a key");
    X509Ptr cert(X509_new());
    if (!cert) return fail("could not make a certificate");
    X509_set_version(cert.get(), 2);
    unsigned char serial[16];
    RAND_bytes(serial, sizeof serial);
    serial[0] &= 0x7F;  // positive
    BIGNUM* bn = BN_bin2bn(serial, sizeof serial, nullptr);
    BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(cert.get()));
    BN_free(bn);
    X509_gmtime_adj(X509_getm_notBefore(cert.get()), -24L * 3600);
    X509_gmtime_adj(X509_getm_notAfter(cert.get()), 20L * 365 * 24 * 3600);  // the pin, not the dates, is what counts
    X509_set_pubkey(cert.get(), key.get());
    X509_NAME* name = X509_get_subject_name(cert.get());
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("Candlewick server"), -1, -1, 0);
    X509_set_issuer_name(cert.get(), name);
    if (X509_sign(cert.get(), key.get(), EVP_sha256()) <= 0) return fail("could not sign the certificate");

    Identity id;
    BioPtr cb(BIO_new(BIO_s_mem())), kb(BIO_new(BIO_s_mem()));
    if (!cb || !kb || PEM_write_bio_X509(cb.get(), cert.get()) != 1 ||
        PEM_write_bio_PrivateKey(kb.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr) != 1)
        return fail("could not write the key");
    id.certPem = bioText(cb.get());
    id.keyPem = bioText(kb.get());
    id.pin = spkiPin(key.get());
    id.token = randomToken(32);
    if (id.pin.empty() || id.token.empty()) return fail("could not make the token");
    return id;
}

std::string pinOf(const std::string& certPem) {
    BioPtr b(BIO_new_mem_buf(certPem.data(), static_cast<int>(certPem.size())));
    if (!b) return "";
    X509Ptr cert(PEM_read_bio_X509(b.get(), nullptr, nullptr, nullptr));
    if (!cert) return "";
    EVP_PKEY* key = X509_get0_pubkey(cert.get());
    return key ? spkiPin(key) : "";
}

std::optional<Identity> loadOrCreate(const std::string& path, std::string* err) {
    if (auto text = readFile(path)) {
        try {
            auto j = nlohmann::json::parse(*text);
            Identity id;
            id.token = j.value("token", std::string());
            id.certPem = j.value("cert", std::string());
            id.keyPem = j.value("key", std::string());
            id.pin = pinOf(id.certPem);
            if (id.token.size() >= 32 && !id.keyPem.empty() && !id.pin.empty()) return id;
        } catch (...) {
        }
        if (err) *err = path + " is damaged; delete it to make a new identity (the phone must then pair again)";
        return std::nullopt;
    }
    auto id = makeIdentity(err);
    if (!id) return std::nullopt;
    nlohmann::json j = {{"token", id->token}, {"cert", id->certPem}, {"key", id->keyPem}, {"created", nowSeconds()}};
    // Owner-only from the first byte: the file holds the key and the token.
    if (!writeFile(path, j.dump(1), true)) {
        if (err) *err = "cannot write " + path;
        return std::nullopt;
    }
    return id;
}

std::string pairingCode(const std::string& host, int port, const Identity& id) {
    return "candlewick://pair?host=" + urlEncode(host) + "&port=" + std::to_string(port) + "&token=" + id.token +
           "&pin=" + id.pin;
}

}  // namespace cw::server
