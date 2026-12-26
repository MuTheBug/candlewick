#include "market/flow_data.hpp"

#include <zlib.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <nlohmann/json.hpp>
#include <sstream>
#include <thread>

#include "core/log.hpp"
#include "core/util.hpp"
#include "net/http.hpp"

namespace cw::flow {

namespace {

constexpr double kDay = 86400.0;
constexpr size_t kMaxFile = 4u << 20;          // a day or month of daily bars is a few KB
constexpr double kLookAgain = 7 * kDay;        // when to look again for a coin Binance did not list

long dayNo(double t) { return static_cast<long>(std::floor(t / kDay + 1e-9)); }

// Civil date of a day number (days since 1970-01-01).
void civil(long z, int& y, int& m, int& d) {
    z += 719468;
    const long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
    m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
    y = static_cast<int>(static_cast<long>(yoe) + era * 400 + (m <= 2 ? 1 : 0));
}

long monthStart(long day) {
    int y, m, d;
    civil(day, y, m, d);
    return day - (d - 1);
}

std::string dateText(long day, bool withDay) {
    int y, m, d;
    civil(day, y, m, d);
    char buf[40];
    if (withDay) std::snprintf(buf, sizeof buf, "%04d-%02d-%02d", y, m, d);
    else std::snprintf(buf, sizeof buf, "%04d-%02d", y, m);
    return buf;
}

double shareOf(double quote, double buy) { return quote > 0 ? std::clamp((2 * buy - quote) / quote, -1.0, 1.0) : kNaN; }

uint32_t le32(const std::string& s, size_t i) {
    auto b = [&](size_t k) { return static_cast<uint32_t>(static_cast<unsigned char>(s[i + k])); };
    return b(0) | b(1) << 8 | b(2) << 16 | b(3) << 24;
}
uint32_t le16(const std::string& s, size_t i) {
    return static_cast<uint32_t>(static_cast<unsigned char>(s[i])) | static_cast<uint32_t>(static_cast<unsigned char>(s[i + 1])) << 8;
}

// What is kept of one coin.
struct Kept {
    std::string symbol;             // Binance's name for it; empty: not found there
    double looked = 0;              // when it was looked for in vain (unix seconds)
    long since = -1;                // the first day Binance has (-1 unknown): days before are not asked for
    std::map<long, Day> days;
};
using Store = std::map<std::string, Kept>;

Store loadStore(const std::string& path) {
    Store s;
    auto text = readFile(path);
    if (!text) return s;
    std::istringstream in(*text);
    std::string line;
    if (!std::getline(in, line) || line != "candlewick flow days 1") return s;
    Kept* cur = nullptr;
    while (std::getline(in, line)) {
        std::istringstream row(line);
        std::string a;
        if (!(row >> a)) continue;
        if (a == "coin") {
            std::string base, sym;
            double looked = 0;
            long since = -1;
            if (!(row >> base >> sym >> looked >> since)) {
                cur = nullptr;
                continue;
            }
            cur = &s[base];
            cur->symbol = sym == "-" ? "" : sym;
            cur->looked = looked;
            cur->since = since;
        } else if (cur) {
            std::string share, close;
            if (!(row >> share >> close)) continue;
            const long d = std::strtol(a.c_str(), nullptr, 10);
            const double c = toDouble(close);
            if (d <= 0 || !(c > 0)) continue;
            cur->days[d] = {static_cast<double>(d) * kDay, share == "x" ? kNaN : std::clamp(toDouble(share), -1.0, 1.0), c};
        }
    }
    return s;
}

void saveStore(const std::string& path, const Store& s) {
    std::string out = "candlewick flow days 1\n";
    char buf[96];
    for (const auto& [base, k] : s) {
        std::snprintf(buf, sizeof buf, " %.0f %ld\n", k.looked, k.since);
        out += "coin " + base + " " + (k.symbol.empty() ? std::string("-") : k.symbol) + buf;
        for (const auto& [d, x] : k.days) {
            if (std::isnan(x.share)) std::snprintf(buf, sizeof buf, "%ld x %.8g\n", d, x.close);
            else std::snprintf(buf, sizeof buf, "%ld %.7f %.8g\n", d, x.share, x.close);
            out += buf;
        }
    }
    if (!writeFile(path, out)) logWarn("could not save " + path);
}

enum class Got { Ok, NotThere, Down };  // Down: the source refuses or can't be reached

struct Fetcher {
    Hosts hosts;
    const std::atomic<bool>* cancel;
    std::atomic<bool> apiDown{false};
    long lastDay = 0, firstDay = 0;
    long posted = 0;  // the archive's newest day

    bool stopped() const { return cancel && cancel->load(); }

    HttpResponse get(const std::string& url, int tries) const {
        HttpResponse r;
        for (int i = 0; i < tries && !stopped(); ++i) {
            if (i) std::this_thread::sleep_for(std::chrono::milliseconds(300 * i));
            r = httpRequest("GET", url, {}, {}, 12, cancel);
            if (r.error.empty() && r.status < 500) break;
        }
        return r;
    }

    Got api(const std::string& symbol, int limit, std::vector<Day>& out, int tries = 3) const {
        const HttpResponse r = get(hosts.api + "/fapi/v1/klines?symbol=" + urlEncode(symbol) + "&interval=1d&limit=" + std::to_string(limit), tries);
        if (r.status == 400) return Got::NotThere;  // "Invalid symbol"
        if (!r.ok()) return Got::Down;
        std::string err;
        out = parseKlinesJson(r.body, &err);
        return err.empty() ? Got::Ok : Got::Down;
    }

    Got archive(const std::string& symbol, long day, bool month, std::vector<Day>& out, int tries = 3) const {
        const std::string name = symbol + "-1d-" + dateText(day, !month) + ".zip";
        const HttpResponse r = get(hosts.archive + "/data/futures/um/" + (month ? "monthly" : "daily") + "/klines/" + symbol + "/1d/" + name, tries);
        if (r.status == 404) return Got::NotThere;
        if (!r.ok()) return Got::Down;
        std::string err;
        out = parseKlinesCsv(unzipFirst(r.body, &err));
        return err.empty() && !out.empty() ? Got::Ok : Got::Down;
    }

    void keep(Kept& k, const std::vector<Day>& days) const {
        for (const auto& d : days) {
            const long n = dayNo(d.t);
            if (n >= firstDay && n <= lastDay) k.days[n] = d;  // the day in progress is left out
        }
    }

    // All missing days from the futures candles: one request.
    Got fillApi(Kept& k, const std::string& symbol) const {
        long from = std::max(firstDay, k.since);
        while (from <= lastDay && k.days.count(from)) ++from;
        const int limit = static_cast<int>(std::clamp(lastDay - from + 2, 3L, 1000L));
        std::vector<Day> got;
        const Got g = api(symbol, limit, got);
        if (g != Got::Ok) return g;
        keep(k, got);
        if (!got.empty() && static_cast<int>(got.size()) < limit) k.since = std::max(k.since, dayNo(got.front().t));
        return Got::Ok;
    }

    // The missing days from the archive, newest first: a file per finished month, else per day.
    Got fillArchive(Kept& k, const std::string& symbol) const {
        const long floor = std::max(firstDay, k.since);
        bool any = !k.days.empty();
        int missed = 0;  // files not there in a row: the coin was not listed yet
        long day = posted;
        while (day >= floor && !stopped()) {
            if (k.days.count(day)) {
                --day;
                missed = 0;
                continue;
            }
            const long m0 = monthStart(day);
            const bool wholeMonth = monthStart(posted) != m0;  // a finished month
            long lacking = 0;
            for (long d = std::max(m0, floor); d <= day; ++d) lacking += !k.days.count(d);
            std::vector<Day> got;
            if (wholeMonth && lacking > 5) {
                const Got g = archive(symbol, day, true, got);
                if (g == Got::Down) return g;
                if (g == Got::Ok) {
                    keep(k, got);
                    any = true;
                    missed = 0;
                    if (dayNo(got.front().t) > m0) {  // listed during that month
                        k.since = dayNo(got.front().t);
                        break;
                    }
                    day = m0 - 1;
                    continue;
                }
                // The month's file is posted a day or two into the next one: until then, its days.
                if (monthStart(monthStart(posted) - 1) != m0) {
                    if (any && ++missed >= 2) {
                        k.since = std::max(k.since, k.days.empty() ? day : k.days.begin()->first);
                        break;
                    }
                    if (!any) return Got::NotThere;
                    day = m0 - 1;
                    continue;
                }
            }
            const Got g = archive(symbol, day, false, got);
            if (g == Got::Down) return g;
            if (g == Got::Ok) {
                keep(k, got);
                any = true;
                missed = 0;
            } else if (++missed >= 2) {
                if (!any) return Got::NotThere;
                k.since = std::max(k.since, k.days.empty() ? day : k.days.begin()->first);
                break;
            }
            --day;
        }
        return Got::Ok;
    }
};

}  // namespace

Hosts defaultHosts() {
    Hosts h;
    if (const char* v = std::getenv("CANDLEWICK_BINANCE_REST"); v && *v) h.api = v;
    if (const char* v = std::getenv("CANDLEWICK_BINANCE_ARCHIVE"); v && *v) h.archive = v;
    return h;
}

std::string keptPath() { return dataDir() + "/flow_days.txt"; }

std::vector<std::string> binanceNames(const std::string& base) {
    std::string root = base;
    for (const char* p : {"1000000", "100000", "10000", "1000", "1M"}) {
        const std::string s = p;
        if (root.size() > s.size() && root.compare(0, s.size(), s) == 0 && std::isalpha(static_cast<unsigned char>(root[s.size()]))) {
            root = root.substr(s.size());
            break;
        }
    }
    if (root == base && base.size() > 4 && base.compare(base.size() - 4, 4, "1000") == 0 &&
        std::isalpha(static_cast<unsigned char>(base[base.size() - 5])))
        root = base.substr(0, base.size() - 4);  // Bybit's SHIB1000
    std::vector<std::string> out = {base + "USDT"};
    for (const std::string& n : {"1000" + root, root, "1000000" + root, "1M" + root, "10000" + root})
        if (std::find(out.begin(), out.end(), n + "USDT") == out.end()) out.push_back(n + "USDT");
    return out;
}

std::vector<Day> parseKlinesJson(const std::string& body, std::string* err) {
    std::vector<Day> out;
    try {
        const auto j = nlohmann::json::parse(body);
        if (!j.is_array()) {
            if (err) *err = "not a list of candles";
            return out;
        }
        for (const auto& r : j) {
            if (!r.is_array() || r.size() < 11 || !r[0].is_number()) continue;
            auto num = [&](size_t i) { return r[i].is_string() ? toDouble(r[i].get<std::string>()) : r[i].is_number() ? r[i].get<double>() : 0.0; };
            const double close = num(4);
            if (close > 0) out.push_back({r[0].get<double>() / 1000.0, shareOf(num(7), num(10)), close});
        }
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return {};
    }
    return out;
}

std::vector<Day> parseKlinesCsv(const std::string& csv) {
    std::vector<Day> out;
    std::istringstream in(csv);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || !std::isdigit(static_cast<unsigned char>(line[0]))) continue;  // the header row
        std::vector<std::string> f;
        std::istringstream row(line);
        std::string cell;
        while (std::getline(row, cell, ',')) f.push_back(cell);
        if (f.size() < 11) continue;
        double t = toDouble(f[0]);
        t /= t > 1e14 ? 1e6 : 1e3;  // microseconds in some files
        const double close = toDouble(f[4]);
        if (t > 0 && close > 0) out.push_back({t, shareOf(toDouble(f[7]), toDouble(f[10])), close});
    }
    return out;
}

std::string unzipFirst(const std::string& zip, std::string* err) {
    auto fail = [&](const char* why) {
        if (err) *err = why;
        return std::string();
    };
    // The central directory (at the end) has the sizes even when the local header does not.
    if (zip.size() < 22) return fail("not a zip file");
    size_t end = zip.size() - 22;
    while (end > 0 && le32(zip, end) != 0x06054b50) --end;
    if (le32(zip, end) != 0x06054b50) return fail("not a zip file");
    const size_t dir = le32(zip, end + 16);
    if (dir + 46 > zip.size() || le32(zip, dir) != 0x02014b50) return fail("broken zip file");
    const uint32_t method = le16(zip, dir + 10), crc = le32(zip, dir + 16);
    const size_t packed = le32(zip, dir + 20), size = le32(zip, dir + 24), local = le32(zip, dir + 42);
    if (local + 30 > zip.size() || le32(zip, local) != 0x04034b50) return fail("broken zip file");
    const size_t data = local + 30 + le16(zip, local + 26) + le16(zip, local + 28);
    if (data > zip.size() || packed > zip.size() - data || size > kMaxFile) return fail("broken zip file");
    std::string out;
    if (method == 0) {
        out = zip.substr(data, packed);
    } else if (method == 8) {
        out.resize(size);
        z_stream z{};
        if (inflateInit2(&z, -MAX_WBITS) != Z_OK) return fail("zlib");
        z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(zip.data() + data));
        z.avail_in = static_cast<uInt>(packed);
        z.next_out = reinterpret_cast<Bytef*>(out.data());
        z.avail_out = static_cast<uInt>(size);
        const int rc = inflate(&z, Z_FINISH);
        const bool whole = rc == Z_STREAM_END && z.total_out == size;
        inflateEnd(&z);
        if (!whole) return fail("broken zip file");
    } else {
        return fail("unknown compression");
    }
    if (out.size() != size || crc32(0, reinterpret_cast<const Bytef*>(out.data()), static_cast<uInt>(out.size())) != crc)
        return fail("broken zip file");
    return out;
}

bool sameCoin(const std::vector<Candle>& bybit, const std::vector<Day>& binance) {
    std::map<long, double> there;
    for (const auto& d : binance) there[dayNo(d.t)] = d.close;
    std::vector<double> lr;  // log10 of the price ratio on the last common days
    for (size_t i = bybit.size(); i-- > 0 && lr.size() < 20;) {
        auto it = there.find(dayNo(bybit[i].t));
        if (it != there.end() && it->second > 0 && bybit[i].c > 0) lr.push_back(std::log10(bybit[i].c / it->second));
    }
    if (lr.size() < 3) return false;
    std::sort(lr.begin(), lr.end());
    const double mid = lr[lr.size() / 2];
    return std::fabs(mid) < 7.5 && std::fabs(mid - std::round(mid)) < 0.0126;  // within 3% of a power of ten
}

Data download(const std::map<std::string, std::vector<Candle>>& bars, double lastDay, int days, const std::atomic<bool>* cancel,
              const std::function<void(int, int)>& progress, const Hosts& hosts, const std::string& pathIn) {
    const std::string path = pathIn.empty() ? keptPath() : pathIn;
    Store store = loadStore(path);
    Data out;
    Fetcher f;
    f.hosts = hosts;
    f.cancel = cancel;
    f.lastDay = dayNo(lastDay);
    f.firstDay = f.lastDay - std::max(days, 30) + 1;
    const double now = nowSeconds();

    std::vector<std::string> todo;
    for (const auto& [base, cs] : bars) {
        auto it = store.find(base);
        if (it != store.end() && it->second.symbol.empty() && now - it->second.looked < kLookAgain) continue;  // not on Binance
        bool whole = it != store.end();
        for (long d = whole ? std::max(f.firstDay, it->second.since) : 0; whole && d <= f.lastDay; ++d) whole = it->second.days.count(d) > 0;
        if (!whole) todo.push_back(base);
    }

    if (!todo.empty()) {
        // Which source answers: the futures candles, else the archive and the newest day it has.
        std::vector<Day> probe;
        bool useApi = f.api("BTCUSDT", 3, probe, 2) == Got::Ok && !probe.empty();
        bool useArchive = false;
        auto openArchive = [&] {
            for (long d = f.lastDay; d > f.lastDay - 6 && !f.stopped(); --d) {
                std::vector<Day> got;
                const Got g = f.archive("BTCUSDT", d, false, got, 2);
                if (g == Got::Down) return false;
                if (g == Got::Ok) {
                    f.posted = d;
                    return true;
                }
            }
            return false;
        };
        if (!useApi) useArchive = openArchive();
        std::mutex mu;
        std::atomic<int> done{0}, failed{0}, fromApi{0}, fromArchive{0};
        auto run = [&](bool viaApi, std::vector<std::string>& list, size_t threads) {
            std::vector<std::string> left;
            std::atomic<size_t> next{0};
            auto work = [&] {
                for (size_t i; (i = next++) < list.size();) {
                    if (f.stopped()) return;
                    const std::string& base = list[i];
                    if (viaApi && f.apiDown) {
                        std::lock_guard lock(mu);
                        left.push_back(base);
                        continue;
                    }
                    Kept k;
                    {
                        std::lock_guard lock(mu);
                        auto it = store.find(base);
                        if (it != store.end()) k = it->second;
                    }
                    const std::vector<std::string> names = k.symbol.empty() ? binanceNames(base) : std::vector<std::string>{k.symbol};
                    Got g = Got::NotThere;
                    bool found = false;
                    for (const auto& name : names) {
                        Kept t = k;
                        g = viaApi ? f.fillApi(t, name) : f.fillArchive(t, name);
                        if (f.stopped()) break;
                        std::vector<Day> all;
                        for (const auto& [d, x] : t.days) all.push_back(x);
                        // On a broken connection too: what came is kept, the rest is asked for next time.
                        if (g != Got::NotThere && (!k.symbol.empty() || sameCoin(bars.at(base), all))) {
                            k = std::move(t);
                            k.symbol = name;
                            found = true;
                        }
                        if (found || g == Got::Down) break;
                    }
                    if (f.stopped()) return;
                    if (g == Got::Down && viaApi) {
                        f.apiDown = true;  // refused half-way (too many requests, a block): the archive does the rest
                        std::lock_guard lock(mu);
                        left.push_back(base);
                        continue;
                    }
                    if (g == Got::Down) ++failed;
                    else if (!found && k.symbol.empty()) k.looked = now;
                    if (g != Got::Down || found) {
                        (viaApi ? fromApi : fromArchive) += found;
                        std::lock_guard lock(mu);
                        store[base] = std::move(k);
                    }
                    const int n = ++done;
                    if (progress) {
                        std::lock_guard lock(mu);
                        progress(n, static_cast<int>(todo.size()));
                    }
                }
            };
            std::vector<std::thread> pool;
            for (size_t t = 0; t < std::min(threads, list.size()); ++t) pool.emplace_back(work);
            for (auto& t : pool) t.join();
            list = std::move(left);
        };
        std::vector<std::string> list = todo;
        if (useApi) {
            run(true, list, 4);
            if (!list.empty() && !f.stopped()) useArchive = openArchive();
        }
        if (useArchive && !list.empty()) run(false, list, 16);
        else if (!list.empty() && !f.stopped()) failed += static_cast<int>(list.size());
        if (f.stopped()) out.error = "cancelled";
        else if (!useApi && !useArchive) out.error = "neither Binance nor its archive can be reached";
        out.failed = failed;
        out.source = fromApi > 0 ? "Binance" : fromArchive > 0 ? "Binance's archive" : "";
        for (auto& [base, k] : store) k.days.erase(k.days.begin(), k.days.lower_bound(f.firstDay - 10));
        saveStore(path, store);
    }

    std::vector<long> last;
    for (const auto& [base, cs] : bars) {
        auto it = store.find(base);
        if (it == store.end() || it->second.symbol.empty()) {
            out.unlisted += it != store.end();
            continue;
        }
        std::vector<Day> v;
        for (const auto& [d, x] : it->second.days)
            if (d >= f.firstDay && d <= f.lastDay) v.push_back(x);
        if (v.empty()) continue;
        last.push_back(dayNo(v.back().t));
        out.coins[base] = std::move(v);
    }
    if (!last.empty()) {
        std::sort(last.begin(), last.end());
        out.newest = static_cast<double>(last[last.size() / 5]) * kDay;  // four in five have it
    }
    return out;
}

}  // namespace cw::flow
