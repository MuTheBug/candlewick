#include "news/news.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <ctime>
#include <map>
#include <nlohmann/json.hpp>

#include "core/util.hpp"
#include "net/http.hpp"

namespace cw::news {

namespace {

// Content of the first <tag>...</tag> (attributes allowed on the open tag).
std::string tagText(const std::string& s, const std::string& tag) {
    size_t a = s.find("<" + tag);
    while (a != std::string::npos) {
        char next = a + tag.size() + 1 < s.size() ? s[a + tag.size() + 1] : '>';
        if (next == '>' || next == ' ') break;
        a = s.find("<" + tag, a + 1);
    }
    if (a == std::string::npos) return {};
    size_t gt = s.find('>', a);
    if (gt == std::string::npos) return {};
    if (s[gt - 1] == '/') return {};
    size_t b = s.find("</" + tag + ">", gt);
    if (b == std::string::npos) return {};
    return s.substr(gt + 1, b - gt - 1);
}

void appendUtf8(std::string& out, unsigned long cp) {
    if (cp < 0x80) out += static_cast<char>(cp);
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

std::string decodeEntities(const std::string& s) {
    static const std::map<std::string, std::string> named = {
        {"amp", "&"}, {"lt", "<"}, {"gt", ">"}, {"quot", "\""}, {"apos", "'"}, {"nbsp", " "},
        {"rsquo", "'"}, {"lsquo", "'"}, {"rdquo", "\""}, {"ldquo", "\""}, {"mdash", "-"}, {"ndash", "-"}, {"hellip", "..."}};
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') {
            out += s[i];
            continue;
        }
        size_t semi = s.find(';', i);
        if (semi == std::string::npos || semi - i > 10) {
            out += s[i];
            continue;
        }
        std::string ent = s.substr(i + 1, semi - i - 1);
        if (!ent.empty() && ent[0] == '#') {
            unsigned long cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::strtoul(ent.c_str() + 2, nullptr, 16)
                                                                                 : std::strtoul(ent.c_str() + 1, nullptr, 10);
            if (cp) appendUtf8(out, cp);
            i = semi;
        } else if (auto it = named.find(ent); it != named.end()) {
            out += it->second;
            i = semi;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string cleanText(std::string s) {
    // CDATA wrapper.
    if (size_t a = s.find("<![CDATA["); a != std::string::npos) {
        size_t b = s.find("]]>", a);
        s = s.substr(a + 9, b == std::string::npos ? std::string::npos : b - a - 9);
    }
    s = decodeEntities(s);
    // Remove HTML tags (feeds often put HTML in descriptions; entities may have produced them).
    std::string out;
    bool inTag = false;
    for (char ch : s) {
        if (ch == '<') inTag = true;
        else if (ch == '>') inTag = false;
        else if (!inTag) out += (ch == '\n' || ch == '\r' || ch == '\t') ? ' ' : ch;
    }
    // Collapse spaces.
    std::string collapsed;
    for (char ch : out)
        if (!(ch == ' ' && !collapsed.empty() && collapsed.back() == ' ')) collapsed += ch;
    return trim(collapsed);
}

std::string shorten(const std::string& s, size_t max) {
    if (s.size() <= max) return s;
    size_t cut = s.rfind(' ', max);
    return s.substr(0, cut == std::string::npos ? max : cut) + "...";
}

// Common names, so "Ethereum" matches ETH headlines.
const std::map<std::string, std::vector<std::string>>& coinNames() {
    static const std::map<std::string, std::vector<std::string>> m = {
        {"BTC", {"bitcoin"}},          {"ETH", {"ethereum", "ether "}}, {"SOL", {"solana"}},
        {"XRP", {"ripple", "xrp"}},    {"DOGE", {"dogecoin"}},          {"BNB", {"binance coin", "bnb chain"}},
        {"ADA", {"cardano"}},          {"AVAX", {"avalanche"}},         {"DOT", {"polkadot"}},
        {"LINK", {"chainlink"}},       {"TRX", {"tron"}},               {"TON", {"toncoin", "telegram's ton"}},
        {"LTC", {"litecoin"}},         {"SUI", {"sui network"}},        {"NEAR", {"near protocol"}},
        {"APT", {"aptos"}},            {"ARB", {"arbitrum"}},           {"OP", {"optimism"}},
        {"PEPE", {"pepe"}},            {"SHIB", {"shiba inu"}},         {"HYPE", {"hyperliquid"}},
        {"UNI", {"uniswap"}},          {"AAVE", {"aave"}},              {"ATOM", {"cosmos"}},
        {"FIL", {"filecoin"}},         {"ETC", {"ethereum classic"}},   {"BCH", {"bitcoin cash"}},
        {"WIF", {"dogwifhat"}},        {"ENA", {"ethena"}},             {"TAO", {"bittensor"}},
    };
    return m;
}

bool mentionsTicker(const std::string& text, const std::string& ticker) {
    for (size_t p = text.find(ticker); p != std::string::npos; p = text.find(ticker, p + 1)) {
        bool startOk = p == 0 || !std::isalnum(static_cast<unsigned char>(text[p - 1]));
        size_t e = p + ticker.size();
        bool endOk = e >= text.size() || !std::isalnum(static_cast<unsigned char>(text[e]));
        if (startOk && endOk) return true;
    }
    return false;
}

}  // namespace

double parseRfc822(const std::string& text) {
    std::string t = trim(text);
    std::tm tm{};
    const char* rest = strptime(t.c_str(), "%a, %d %b %Y %H:%M:%S", &tm);
    if (!rest) rest = strptime(t.c_str(), "%d %b %Y %H:%M:%S", &tm);
    if (!rest) return 0;
    double ts = static_cast<double>(timegm(&tm));
    std::string tz = trim(rest);
    if (tz.size() >= 5 && (tz[0] == '+' || tz[0] == '-')) {
        int hh = std::atoi(tz.substr(1, 2).c_str()), mm = std::atoi(tz.substr(3, 2).c_str());
        double off = (hh * 3600 + mm * 60) * (tz[0] == '+' ? 1 : -1);
        ts -= off;
    }
    return ts;
}

std::vector<Item> parseRss(const std::string& xml, const std::string& source) {
    std::vector<Item> out;
    size_t pos = 0;
    while ((pos = xml.find("<item", pos)) != std::string::npos) {
        size_t end = xml.find("</item>", pos);
        if (end == std::string::npos) break;
        std::string item = xml.substr(pos, end - pos);
        pos = end + 7;
        Item it;
        it.source = source;
        it.title = cleanText(tagText(item, "title"));
        it.link = cleanText(tagText(item, "link"));
        it.summary = shorten(cleanText(tagText(item, "description")), 260);
        it.time = parseRfc822(cleanText(tagText(item, "pubDate")));
        if (!it.title.empty()) out.push_back(std::move(it));
    }
    return out;
}

std::vector<Item> parseBybitAnnouncements(const std::string& text) {
    std::vector<Item> out;
    try {
        auto j = nlohmann::json::parse(text);
        for (const auto& a : j["result"].value("list", nlohmann::json::array())) {
            Item it;
            it.source = "Bybit announcement";
            if (a.contains("type") && a["type"].is_object()) it.source += " (" + a["type"].value("title", "") + ")";
            it.title = a.value("title", "");
            it.summary = shorten(a.value("description", ""), 200);
            it.link = a.value("url", "");
            it.time = a.value("dateTimestamp", 0.0) / 1000.0;
            if (!it.title.empty()) out.push_back(std::move(it));
        }
    } catch (...) {
    }
    return out;
}

std::vector<Item> forCoin(const std::vector<Item>& all, const std::string& base, size_t max) {
    std::vector<Item> out;
    std::vector<std::string> names;
    if (auto it = coinNames().find(base); it != coinNames().end()) names = it->second;
    for (const auto& n : all) {
        std::string text = n.title + " " + n.summary;
        std::string lower = text;
        for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        bool hit = mentionsTicker(text, base) || mentionsTicker(text, "$" + base);
        for (const auto& nm : names) hit = hit || lower.find(nm) != std::string::npos;
        if (hit) out.push_back(n);
    }
    std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.time > b.time; });
    if (out.size() > max) out.resize(max);
    return out;
}

std::vector<Item> latest(const std::vector<Item>& all, size_t max) {
    std::vector<Item> out = all;
    std::sort(out.begin(), out.end(), [](const Item& a, const Item& b) { return a.time > b.time; });
    if (out.size() > max) out.resize(max);
    return out;
}

std::string toPrompt(const std::vector<Item>& items, double now) {
    std::string out;
    for (const auto& n : items) {
        std::string age = "time unknown";
        if (n.time > now + 60) {
            age = "scheduled for " + fmtTime(n.time, false) + " UTC";
        } else if (n.time > 0) {
            double h = std::max(0.0, now - n.time) / 3600.0;
            age = h < 1 ? std::to_string(static_cast<int>(h * 60)) + " min ago"
                        : h < 48 ? std::to_string(static_cast<int>(h)) + " h ago" : std::to_string(static_cast<int>(h / 24)) + " days ago";
        }
        out += "- [" + age + ", " + n.source + "] " + n.title;
        if (!n.summary.empty()) out += " - " + n.summary;
        out += "\n";
    }
    return out;
}

std::vector<Item> Feed::get(double maxAgeSec, std::vector<std::string>* errors) {
    std::lock_guard lock(mu_);
    if (!cache_.empty() && nowSeconds() - fetchedAt_ < maxAgeSec) return cache_;
    struct Src {
        const char* name;
        const char* url;
        bool rss;
    };
    static const Src sources[] = {
        {"CoinDesk", "https://www.coindesk.com/arc/outboundfeeds/rss/", true},
        {"Cointelegraph", "https://cointelegraph.com/rss", true},
        {"Decrypt", "https://decrypt.co/feed", true},
        {"Bybit", "https://api.bybit.com/v5/announcements/index?locale=en-US&limit=30", false},
    };
    std::vector<Item> all;
    for (const auto& s : sources) {
        const std::vector<std::string> headers = {"Accept: application/rss+xml, application/xml, application/json",
                                                  "User-Agent: Mozilla/5.0 (X11; Linux x86_64) Candlewick/0.1"};
        HttpResponse r = httpRequest("GET", s.url, headers, {}, 25);
        if (!r.ok()) r = httpRequest("GET", s.url, headers, {}, 25);  // one retry
        if (!r.ok()) {
            if (errors) errors->push_back(std::string(s.name) + ": " + (r.error.empty() ? "HTTP " + std::to_string(r.status) : r.error));
            continue;
        }
        auto items = s.rss ? parseRss(r.body, s.name) : parseBybitAnnouncements(r.body);
        all.insert(all.end(), items.begin(), items.end());
    }
    if (!all.empty()) {
        cache_ = std::move(all);
        fetchedAt_ = nowSeconds();
    }
    return cache_;
}

Feed& sharedFeed() {
    static Feed f;
    return f;
}

}  // namespace cw::news
