// HMAC-SHA256 used to sign private Bybit requests.
#pragma once

#include <string>
#include <string_view>

namespace cw {

// Returns the lowercase hex HMAC-SHA256 of `message` keyed with `key`.
std::string hmacSha256Hex(std::string_view key, std::string_view message);

}  // namespace cw
