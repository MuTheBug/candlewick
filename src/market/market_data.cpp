#include "market/market_data.hpp"

#include <algorithm>

#include "bybit/parse.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

using bybit::json;

namespace {
constexpr int kHistoryPage = 1000;
const std::vector<Instrument> kNoInstruments;
const std::vector<Ticker> kNoTickers;
}  // namespace

MarketData::MarketData() : ep_(bybit::endpointsFor(TradeEnv::Paper)) {
    rest_ = std::make_shared<bybit::Rest>(ep_.marketRest);
}

MarketData::~MarketData() {
    ws_.stop();
    historyWorker_.stop();
    bulkWorker_.stop();
}

void MarketData::setEndpoints(const bybit::Endpoints& ep) {
    bool changed = ep.marketRest != ep_.marketRest || ep.marketWs != ep_.marketWs;
    ep_ = ep;
    if (!changed) return;
    rest_ = std::make_shared<bybit::Rest>(ep_.marketRest);
    instruments_.clear();
    instrumentIndex_.clear();
    instrumentsRequested_.clear();
    tickers_.clear();
    tickerIndex_.clear();
    tickersPolledAt_.clear();
    reload();
}

void MarketData::setSeries(Category cat, const std::string& symbol, int tfIndex) {
    tfIndex = std::clamp(tfIndex, 0, static_cast<int>(kTimeframes.size()) - 1);
    bool catChanged = cat != cat_;
    if (!catChanged && symbol == symbol_ && tfIndex == tf_ && !candles_.empty()) return;
    bool symbolChanged = catChanged || symbol != symbol_;
    cat_ = cat;
    symbol_ = symbol;
    tf_ = tfIndex;
    candles_.clear();
    ++version_;
    ++seriesId_;
    exhausted_ = false;
    error_.clear();
    lastClosedBar_ = 0;
    if (symbolChanged) {
        ticker_ = Ticker{};
        ticker_.symbol = symbol;
        bookBids_.clear();
        bookAsks_.clear();
        trades_.clear();
    }
    requestInstruments(cat_);
    requestHistory(false);
    if (catChanged || !ws_.connected()) restartStream();
    else updateTopics();
}

void MarketData::reload() {
    candles_.clear();
    ++version_;
    ++seriesId_;
    exhausted_ = false;
    ticker_ = Ticker{};
    ticker_.symbol = symbol_;
    bookBids_.clear();
    bookAsks_.clear();
    trades_.clear();
    requestInstruments(cat_);
    requestHistory(false);
    restartStream();
}

void MarketData::restartStream() {
    uint64_t epoch = ++streamEpoch_;
    streamDownSince_ = monoSeconds();
    bookBids_.clear();
    bookAsks_.clear();
    std::string url = ep_.marketWs + categoryApi(cat_);
    updateTopics();
    ws_.start(
        url,
        [this, epoch](const std::string& text) {
            try {
                onWsMessage(epoch, text);
            } catch (const std::exception& e) {
                logWarn(std::string("bad stream message: ") + e.what());
            }
        },
        [this, epoch](bool connected, const std::string& info) {
            postToMain([this, epoch, connected, info] {
                if (epoch != streamEpoch_) return;
                wsStatus_ = info;
                if (connected) streamDownSince_ = 0;
                else if (streamDownSince_ == 0) streamDownSince_ = monoSeconds();
                if (!connected) {
                    // The book must be rebuilt from a fresh snapshot after reconnecting.
                    bookBids_.clear();
                    bookAsks_.clear();
                } else {
                    logInfo("market stream " + info + " (" + std::string(categoryApi(cat_)) + ")");
                }
            });
        });
}

void MarketData::updateTopics() {
    std::string tf = timeframe().api;
    ws_.setTopics({
        "kline." + tf + "." + symbol_,
        "tickers." + symbol_,
        "orderbook.50." + symbol_,
        "publicTrade." + symbol_,
    });
}

void MarketData::requestHistory(bool older) {
    // A request for an older series may still be in flight; it is ignored
    // when it lands, so only block on a request for the current series.
    if (loading_ && loadingSid_ == seriesId_) return;
    if (older && (exhausted_ || candles_.empty())) return;
    loading_ = true;
    loadingSid_ = seriesId_;
    uint64_t sid = seriesId_;
    Category cat = cat_;
    std::string sym = symbol_;
    std::string interval = timeframe().api;
    int64_t endMs = older ? static_cast<int64_t>(candles_.front().t * 1000.0) - 1 : 0;
    auto rest = rest_;
    historyWorker_.post([=, this] {
        std::string err;
        auto bars = rest->klines(cat, sym, interval, endMs, kHistoryPage, &err);
        postToMain([=, this, bars = std::move(bars)]() mutable {
            if (sid != seriesId_) {
                if (loadingSid_ == sid) loading_ = false;  // stale answer
                return;
            }
            loading_ = false;
            if (!err.empty()) {
                error_ = "history: " + err;
                logWarn(sym + " " + error_);
                return;
            }
            error_.clear();
            if (bars.size() < static_cast<size_t>(kHistoryPage) / 2 && older) exhausted_ = true;
            if (bars.empty()) {
                exhausted_ = true;
                return;
            }
            if (older) {
                // Prepend bars strictly older than what we have.
                double first = candles_.empty() ? 1e18 : candles_.front().t;
                std::vector<Candle> merged;
                merged.reserve(bars.size() + candles_.size());
                for (const auto& b : bars)
                    if (b.t < first) merged.push_back(b);
                if (merged.empty()) exhausted_ = true;
                merged.insert(merged.end(), candles_.begin(), candles_.end());
                candles_.swap(merged);
            } else {
                // Live updates may have arrived first; keep them (they are newer).
                std::vector<Candle> live;
                live.swap(candles_);
                candles_ = std::move(bars);
                for (const auto& c : live) mergeCandle(c);
                if (candles_.size() < static_cast<size_t>(kHistoryPage) / 2) exhausted_ = true;
            }
            ++version_;
        });
    });
}

void MarketData::loadOlder() { requestHistory(true); }

void MarketData::requestInstruments(Category cat) {
    if (instrumentsRequested_[cat]) return;
    instrumentsRequested_[cat] = true;
    auto rest = rest_;
    bulkWorker_.post([=, this] {
        std::string err;
        auto list = rest->instruments(cat, &err);
        postToMain([=, this, list = std::move(list)]() mutable {
            if (rest != rest_) return;  // endpoints changed meanwhile
            if (list.empty()) {
                instrumentsRequested_[cat] = false;  // allow a retry later
                if (!err.empty()) logWarn(std::string("instruments (") + categoryApi(cat) + "): " + err);
                return;
            }
            std::sort(list.begin(), list.end(),
                      [](const Instrument& a, const Instrument& b) { return a.symbol < b.symbol; });
            auto& idx = instrumentIndex_[cat];
            idx.clear();
            for (size_t i = 0; i < list.size(); ++i) idx[list[i].symbol] = i;
            instruments_[cat] = std::move(list);
        });
    });
}

void MarketData::requestTickers(Category cat) {
    if (tickersInFlight_[cat]) return;
    tickersInFlight_[cat] = true;
    tickersPolledAt_[cat] = monoSeconds();
    auto rest = rest_;
    bulkWorker_.post([=, this] {
        std::string err;
        auto list = rest->tickers(cat, &err);
        postToMain([=, this, list = std::move(list)]() mutable {
            tickersInFlight_[cat] = false;
            if (rest != rest_ || list.empty()) return;
            auto& idx = tickerIndex_[cat];
            idx.clear();
            for (size_t i = 0; i < list.size(); ++i) idx[list[i].symbol] = i;
            tickers_[cat] = std::move(list);
            if (cat == cat_ && streamDownSince_ > 0) {
                // No live stream: the charted symbol's prices come from this poll.
                if (auto it = idx.find(symbol_); it != idx.end()) ticker_ = tickers_[cat][it->second];
            }
            // Price paper positions on symbols that are not streaming. The
            // charted linear symbol is skipped: its stream is fresher.
            if (cat == Category::Linear && priceListener_) {
                bool skipCurrent = cat_ == Category::Linear && ws_.connected();
                for (const auto& t : tickers_[cat]) {
                    if (skipCurrent && t.symbol == symbol_) continue;
                    if (t.last > 0) priceListener_(t.symbol, t.last);
                }
            }
        });
    });
}

void MarketData::pollLatest() {
    if (latestInFlight_ || symbol_.empty() || candles_.empty()) return;
    latestInFlight_ = true;
    latestPolledAt_ = monoSeconds();
    uint64_t sid = seriesId_;
    Category cat = cat_;
    std::string sym = symbol_;
    std::string interval = timeframe().api;
    auto rest = rest_;
    historyWorker_.post([=, this] {
        std::string err;
        auto bars = rest->klines(cat, sym, interval, 0, 3, &err);
        postToMain([=, this, bars = std::move(bars)] {
            latestInFlight_ = false;
            if (sid != seriesId_ || bars.empty() || streamDownSince_ == 0) return;
            for (const auto& b : bars) mergeCandle(b);
            // Every bar but the newest has closed.
            if (bars.size() >= 2) lastClosedBar_ = std::max(lastClosedBar_, bars[bars.size() - 2].t);
            ++version_;
        });
    });
}

void MarketData::update() {
    double now = monoSeconds();
    if (streamDownSince_ > 0 && now - streamDownSince_ > 15.0 && now - latestPolledAt_ > 4.0) pollLatest();
    if (now - tickersPolledAt_[Category::Linear] > 5.0) requestTickers(Category::Linear);
    if (cat_ != Category::Linear && now - tickersPolledAt_[cat_] > 10.0) requestTickers(cat_);
    if (!instrumentsRequested_[cat_]) requestInstruments(cat_);
    if (!instrumentsRequested_[Category::Linear]) requestInstruments(Category::Linear);
}

void MarketData::mergeCandle(const Candle& c) {
    if (candles_.empty() || c.t > candles_.back().t) {
        candles_.push_back(c);
        return;
    }
    if (c.t == candles_.back().t) {
        candles_.back() = c;
        return;
    }
    auto it = std::lower_bound(candles_.begin(), candles_.end(), c.t,
                               [](const Candle& a, double t) { return a.t < t; });
    if (it != candles_.end() && it->t == c.t) *it = c;
    else candles_.insert(it, c);
}

void MarketData::onWsMessage(uint64_t epoch, const std::string& text) {
    json j;
    try {
        j = json::parse(text);
    } catch (...) {
        return;
    }
    if (!j.contains("topic")) return;  // pong / subscribe acks
    std::string topic = j["topic"].get<std::string>();
    std::string type = j.value("type", std::string("snapshot"));
    json data = j.contains("data") ? j["data"] : json();

    // Parse on the socket thread, apply on the UI thread.
    if (topic.rfind("kline.", 0) == 0) {
        std::vector<std::pair<Candle, bool>> bars;
        for (const auto& item : data) {
            bool confirm = false;
            Candle c = bybit::parseWsKline(item, &confirm);
            bars.push_back({c, confirm});
        }
        postToMain([this, epoch, topic, bars = std::move(bars)] {
            if (epoch != streamEpoch_ || topic != "kline." + std::string(timeframe().api) + "." + symbol_) return;
            for (const auto& [c, confirm] : bars) {
                mergeCandle(c);
                if (confirm) lastClosedBar_ = std::max(lastClosedBar_, c.t);
            }
            ++version_;
        });
    } else if (topic.rfind("tickers.", 0) == 0) {
        postToMain([this, epoch, topic, type, data] {
            if (epoch != streamEpoch_ || topic != "tickers." + symbol_) return;
            if (type == "snapshot") {
                ticker_ = Ticker{};
            }
            bybit::mergeTicker(data, ticker_);
            ticker_.symbol = symbol_;
        });
    } else if (topic.rfind("orderbook.", 0) == 0) {
        std::vector<BookLevel> b, a;
        for (const auto& lvl : data.value("b", json::array()))
            if (lvl.size() >= 2) b.push_back({toDouble(lvl[0].get<std::string>()), toDouble(lvl[1].get<std::string>())});
        for (const auto& lvl : data.value("a", json::array()))
            if (lvl.size() >= 2) a.push_back({toDouble(lvl[0].get<std::string>()), toDouble(lvl[1].get<std::string>())});
        postToMain([this, epoch, topic, type, b = std::move(b), a = std::move(a)] {
            if (epoch != streamEpoch_ || topic != "orderbook.50." + symbol_) return;
            if (type == "snapshot") {
                bookBids_.clear();
                bookAsks_.clear();
            }
            for (const auto& l : b) {
                if (l.size == 0) bookBids_.erase(l.price);
                else bookBids_[l.price] = l.size;
            }
            for (const auto& l : a) {
                if (l.size == 0) bookAsks_.erase(l.price);
                else bookAsks_[l.price] = l.size;
            }
        });
    } else if (topic.rfind("publicTrade.", 0) == 0) {
        std::vector<PublicTrade> list;
        for (const auto& item : data) {
            PublicTrade t;
            t.time = bybit::num(item, "T") / 1000.0;
            t.price = bybit::num(item, "p");
            t.size = bybit::num(item, "v");
            t.buy = bybit::str(item, "S") == "Buy";
            list.push_back(t);
        }
        postToMain([this, epoch, topic, list = std::move(list)] {
            if (epoch != streamEpoch_ || topic != "publicTrade." + symbol_) return;
            for (const auto& t : list) {
                trades_.push_front(t);
                ticker_.last = t.price;
            }
            while (trades_.size() > 200) trades_.pop_back();
            if (!list.empty() && priceListener_ && cat_ == Category::Linear)
                priceListener_(symbol_, list.back().price);
        });
    }
}

std::vector<BookLevel> MarketData::bids(size_t depth) const {
    std::vector<BookLevel> out;
    for (const auto& [p, s] : bookBids_) {
        if (out.size() >= depth) break;
        out.push_back({p, s});
    }
    return out;
}

std::vector<BookLevel> MarketData::asks(size_t depth) const {
    std::vector<BookLevel> out;
    for (const auto& [p, s] : bookAsks_) {
        if (out.size() >= depth) break;
        out.push_back({p, s});
    }
    return out;
}

double MarketData::lastPrice() const {
    if (ticker_.last > 0) return ticker_.last;
    if (!candles_.empty()) return candles_.back().c;
    return 0;
}

const std::vector<Instrument>& MarketData::instruments(Category cat) const {
    auto it = instruments_.find(cat);
    return it != instruments_.end() ? it->second : kNoInstruments;
}

const Instrument* MarketData::instrument(Category cat, const std::string& symbol) const {
    auto it = instrumentIndex_.find(cat);
    if (it == instrumentIndex_.end()) return nullptr;
    auto jt = it->second.find(symbol);
    if (jt == it->second.end()) return nullptr;
    return &instruments_.at(cat)[jt->second];
}

const std::vector<Ticker>& MarketData::tickers(Category cat) const {
    auto it = tickers_.find(cat);
    return it != tickers_.end() ? it->second : kNoTickers;
}

const Ticker* MarketData::tickerFor(Category cat, const std::string& symbol) const {
    auto it = tickerIndex_.find(cat);
    if (it == tickerIndex_.end()) return nullptr;
    auto jt = it->second.find(symbol);
    if (jt == it->second.end()) return nullptr;
    return &tickers_.at(cat)[jt->second];
}

}  // namespace cw
