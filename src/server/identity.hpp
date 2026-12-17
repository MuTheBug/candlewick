// The VPS server's identity and the pairing code the phone uses to reach it.
//
// There is no certificate authority between a phone and its owner's VPS, so
// the server makes its own TLS key and self-signed certificate on first start
// and the phone pins the key: the pairing code carries the SHA-256 of the
// server's public key (its SubjectPublicKeyInfo, as Android's
// PublicKey.getEncoded() and curl's --pinnedpubkey see it). Only a server
// holding that key can complete a TLS handshake with the app, so nobody on the
// network can read or change the traffic, and the access token in the code
// (256 random bits) lets only that phone in.
#pragma once

#include <optional>
#include <string>

namespace cw::server {

struct Identity {
    std::string token;    // the access token (base64url)
    std::string certPem;  // self-signed certificate
    std::string keyPem;   // its private key (P-256)
    std::string pin;      // base64url SHA-256 of the public key
};

// A fresh key, certificate and token. `err` gets the reason on failure.
std::optional<Identity> makeIdentity(std::string* err);
// The pin of a PEM certificate ("" if it cannot be read).
std::string pinOf(const std::string& certPem);
// `bytes` random bytes from the system's secure generator, base64url.
std::string randomToken(size_t bytes = 32);

// Loads `path` (JSON) or creates it with a new identity, readable by the owner only.
std::optional<Identity> loadOrCreate(const std::string& path, std::string* err);

// candlewick://pair?host=H&port=P&token=T&pin=K
std::string pairingCode(const std::string& host, int port, const Identity& id);

std::string base64url(const unsigned char* data, size_t n);

}  // namespace cw::server
