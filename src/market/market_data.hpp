// Market data for the chart: candle history from REST, live candles, ticker,
// order book and trades from the public WebSocket, plus instrument specs and
// a periodic all-symbols ticker poll (used by the watchlist and to price
// paper positions on symbols that are not on screen).
//
// Threading: network work runs on a Worker and the WebSocket thread; results
// are posted to the UI thread. Every accessor below is for the UI thread only.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "bybit/rest.hpp"
#include "core/task_queue.hpp"
#include "core/types.hpp"
#include "net/ws_client.hpp"

namespace cw {

class MarketData {
public:
    using PriceListener = std::function<void(const std::string& symbol, double price)>;

    MarketData();
    ~MarketData();

    // Market endpoints (mainnet or testnet). Reloads everything.
    void setEndpoints(const bybit::Endpoints& ep);
    void setSeries(Category cat, const std::string& symbol, int tfIndex);
    void loadOlder();
    void reload();

    // Called once per frame: periodic polls and housekeeping.
    void update();

    void setPriceListener(PriceListener fn) { priceListener_ = std::move(fn); }

    Category category() const { return cat_; }
    const std::string& symbol() const { return symbol_; }
    int tfIndex() const { return tf_; }
    const Timeframe& timeframe() const { return kTimeframes[static_cast<size_t>(tf_)]; }

    const std::vector<Candle>& candles() const { return candles_; }
    uint64_t version() const { return version_; }      // changes whenever candles change
    uint64_t seriesId() const { return seriesId_; }    // changes when symbol/timeframe changes
    bool loading() const { return loading_; }
    bool historyExhausted() const { return exhausted_; }
    const std::string& error() const { return error_; }
    double lastClosedBarTime() const { return lastClosedBar_; }

    const Ticker& ticker() const { return ticker_; }
    std::vector<BookLevel> bids(size_t depth) const;
    std::vector<BookLevel> asks(size_t depth) const;
    const std::deque<PublicTrade>& trades() const { return trades_; }
    double lastPrice() const;

    const std::vector<Instrument>& instruments(Category cat) const;
    const Instrument* instrument(Category cat, const std::string& symbol) const;
    const Instrument* currentInstrument() const { return instrument(cat_, symbol_); }
    const std::vector<Ticker>& tickers(Category cat) const;
    const Ticker* tickerFor(Category cat, const std::string& symbol) const;

    bool wsConnected() const { return ws_.connected(); }
    const std::string& wsStatus() const { return wsStatus_; }

private:
    void restartStream();
    void updateTopics();
    void requestHistory(bool older);
    void requestInstruments(Category cat);
    void requestTickers(Category cat);
    void pollLatest();
    void onWsMessage(uint64_t epoch, const std::string& text);
    void mergeCandle(const Candle& c);

    Worker historyWorker_{"history"};  // candle history (latency matters)
    Worker bulkWorker_{"bulk"};        // instruments and all-symbol tickers
    WsClient ws_;
    bybit::Endpoints ep_;
    std::shared_ptr<bybit::Rest> rest_;

    Category cat_ = Category::Linear;
    std::string symbol_ = "BTCUSDT";
    int tf_ = 5;

    std::vector<Candle> candles_;
    uint64_t version_ = 1;
    uint64_t seriesId_ = 1;
    uint64_t streamEpoch_ = 1;
    bool loading_ = false;
    uint64_t loadingSid_ = 0;  // series the in-flight history request is for
    bool exhausted_ = false;
    std::string error_;
    double lastClosedBar_ = 0;
    // While the live stream is down (a network that blocks it, an outage), the
    // newest bars come from REST every few seconds so the chart keeps moving.
    double streamDownSince_ = 0;
    double latestPolledAt_ = 0;
    bool latestInFlight_ = false;

    Ticker ticker_;
    std::map<double, double, std::greater<double>> bookBids_;
    std::map<double, double> bookAsks_;
    std::deque<PublicTrade> trades_;
    std::string wsStatus_ = "connecting";

    std::map<Category, std::vector<Instrument>> instruments_;
    std::map<Category, std::map<std::string, size_t>> instrumentIndex_;
    std::map<Category, bool> instrumentsRequested_;
    std::map<Category, std::vector<Ticker>> tickers_;
    std::map<Category, std::map<std::string, size_t>> tickerIndex_;
    std::map<Category, double> tickersPolledAt_;
    std::map<Category, bool> tickersInFlight_;

    PriceListener priceListener_;
};

}  // namespace cw
