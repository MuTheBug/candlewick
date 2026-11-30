// Minimal blocking HTTP client on top of libcurl. Call it from worker
// threads only; each call uses its own curl handle, so it is thread-safe.
#pragma once

#include <string>
#include <vector>

namespace cw {

struct HttpResponse {
    long status = 0;     // HTTP status, 0 when the request never completed
    std::string body;
    std::string error;   // transport error text (DNS, TLS, timeout...)
    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

void httpGlobalInit();
void httpGlobalCleanup();

HttpResponse httpRequest(const std::string& method, const std::string& url,
                         const std::vector<std::string>& headers = {},
                         const std::string& body = {}, long timeoutSeconds = 15);

// Percent-encodes a query-string value.
std::string urlEncode(const std::string& s);

}  // namespace cw
