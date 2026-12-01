// Crypto news for the AI: headlines from public RSS feeds (CoinDesk,
// Cointelegraph, Decrypt) and Bybit's own announcements (listings,
// delistings, maintenance). No API keys are needed. Results are cached for a
// few minutes so many symbols can share one download.
#pragma once

#include <mutex>
#include <string>
#include <vector>

namespace cw::news {

struct Item {
    double time = 0;  // unix seconds (0 = unknown)
    std::string source;
    std::string title;
    std::string summary;
    std::string link;
};

// Parses an RSS 2.0 document (tolerant: CDATA, HTML entities, tags in text).
std::vector<Item> parseRss(const std::string& xml, const std::string& source);
// Parses Bybit's /v5/announcements/index JSON.
std::vector<Item> parseBybitAnnouncements(const std::string& json);
// "Mon, 01 Dec 2026 10:00:00 +0000" -> unix seconds (0 if unreadable).
double parseRfc822(const std::string& text);

// Headlines that mention the coin (ticker or common name), newest first.
std::vector<Item> forCoin(const std::vector<Item>& all, const std::string& baseCoin, size_t max = 8);
// General market headlines (no coin filter), newest first.
std::vector<Item> latest(const std::vector<Item>& all, size_t max = 10);

// Compact text block for prompts.
std::string toPrompt(const std::vector<Item>& items, double now);

// Downloads every source (blocking; call from a worker thread). Cached for
// `maxAgeSec`; failures of single sources are reported in `errors`.
class Feed {
public:
    std::vector<Item> get(double maxAgeSec = 600, std::vector<std::string>* errors = nullptr);

private:
    std::mutex mu_;
    std::vector<Item> cache_;
    double fetchedAt_ = 0;
};

Feed& sharedFeed();

}  // namespace cw::news
