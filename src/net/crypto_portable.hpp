// HMAC-SHA256 without OpenSSL, for platforms that do not ship it (Android).
// The desktop build keeps OpenSSL (crypto.cpp) and its tests check that both
// give the same signatures.
#pragma once

#include <string>
#include <string_view>

namespace cw {

// Lowercase hex HMAC-SHA256 of `message` keyed with `key`.
std::string hmacSha256HexPortable(std::string_view key, std::string_view message);

// Lowercase hex SHA-256 of `data`.
std::string sha256HexPortable(std::string_view data);

}  // namespace cw
