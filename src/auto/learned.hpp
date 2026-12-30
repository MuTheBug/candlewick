// The learned engine: the larger part of the strategy (strategy/PROTOCOL15.md, PROTOCOL16.md). Every hour nine models forecast what each
// coin with a turnover of $1M a day or more will do beyond the market over the next day: four of boosted trees, one more
// for what lies beyond four usual moves, and four small networks that see every coin among the others. They look at 211
// readings of a coin: its moves, turnover, funding, premium and volatility, what its peers do, what Bitcoin does, its open
// interest and how many accounts are long. They were fitted in Python on the past of every coin (strategy/learn3.py) and
// come with the app as plain numbers.
//
// They learn as they go: when it is known what became of the coins they looked at, every leaf that spoke and every weight of the
// networks moves a little towards what would have been right (Mind). Without it they lose a third of their profit within a year.
//
// They learned open interest and accounts from Binance's numbers. Bybit's are held against those; when they do not look
// alike, a second set of models that was fitted without them takes its place.
//
// The forecasts and the daily book of auto/flow.hpp then go through one optimiser that knows how the coins move together:
// a position moves only when what is expected of it pays for the trade, and the whole takes more risk when more is
// expected for it.
//
// A port of strategy/appengine3.py; tests check it against the Python. Forecasts once made are kept, and what was learned (Memory).
// Everything else is worked out anew at each decision, from 60 days before.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cw::learned {

inline constexpr int kDays = 240;       // days of hourly candles it reads, and those of today
inline constexpr int kBack = 60;        // days whose decisions it works out again
inline constexpr int kBar = 4;          // hours of the longer candles it also goes by
inline constexpr int kTop = 400;        // coins it looks at: those with the most turnover,
inline constexpr double kLooked = 1e6;  // and at least this much a day, USDT;
inline constexpr double kTraded = 1.5e6;  // to be traded, this much
inline constexpr int kMinAge = 14;      // days listed before it looks at a coin
inline constexpr int kCrowdHours = 3600;  // the hours of open interest and accounts it looks back on: 150 days
inline constexpr size_t kReadings = 211;  // what the models see of a coin
inline constexpr int kLongest = 24;       // hours the models that learn look ahead at most

// One coin's hours, oldest first; the last one closes at the decision (Market::early). NaN where nothing is known.
struct Coin {
    std::string base;
    std::vector<float> close, high, low, turnover;  // Market::hours()
    std::vector<float> funding;                     // the rate paid as the hour ended, else 0
    std::vector<float> interest, accounts;          // open interest in coins, and accounts long for each one short, as the hour ended
    std::vector<float> premium;                     // whole bars of kBar hours: the premium index, mean of open, high, low and close
    float top = 0;                                  // its highest price before these hours; 0: there is none
    // For each day (UTC) of the hours, from what was known when the day began:
    std::vector<char> member;                       // one of the coins it looks at
    std::vector<double> adv;                        // median daily turnover of 30 days
    double listed = 0;                              // unix seconds
};

struct Market {
    double at = 0;  // the decision, unix seconds: a full hour
    // Decided a few minutes before it (strategy/PROTOCOL23.md): the last hour is what there is of it by then, the funding at its end is the
    // rate announced, and a bar of the premium index that ends with it is not known yet.
    bool early = false;
    std::vector<Coin> coins;
    long day() const { return static_cast<long>(at / 86400 + 1e-9); }   // the day of the decision, since 1970
    long first() const { return (day() - kDays) * 24; }                 // the number of the first hour
    size_t hours() const { return static_cast<size_t>(static_cast<long>(at / 3600 + 1e-6) - first()); }
    bool barOpen() const { return early && hours() % kBar == 0; }
};

// Boosted trees, one after the other.
class Trees {
public:
    struct Node {
        uint8_t input, flags;  // flags: 1 a missing value goes left; the rest / 2: 1 zero is missing, 2 NaN is
        int8_t left, right;    // a node, or ~leaf
        float threshold;
    };
    // The leaf a row comes to in one tree: its number among the leaves of all trees.
    uint32_t leaf(uint32_t tree, const float* x) const;
    uint32_t size() const { return static_cast<uint32_t>(trees_.size()); }
    // One more, from its bytes; false when it cannot be. `reading`: which of the readings each of its inputs is. What its
    // leaves say goes to the end of `leaves`.
    bool add(const std::string& bytes, size_t& at, size_t end, const std::vector<uint8_t>& reading, std::vector<float>& leaves);

private:
    struct Tree {
        uint32_t node, leaf, leaves;
    };
    std::vector<Node> nodes_;
    std::vector<Tree> trees_;
};

// What learning changes in a set of models.
struct Mind {
    long at = 0;                     // the hour (since 1970) up to which it has learned
    std::vector<float> leaves;       // what the leaves say, tree by tree
    std::vector<float> weights;      // of the networks, one after the other
    std::vector<float> slope, size;  // of each weight: its usual gradient, and the usual square of that (Adam)
    uint32_t steps = 0;              // the networks have made
    bool sound() const;              // no number has gone astray
};

// Five models of trees and four networks. Read from numbers written by strategy/learn3.py.
class Models {
public:
    static std::shared_ptr<const Models> parse(const std::string& bytes);  // null when damaged or made for other readings
    static std::shared_ptr<const Models> full();   // of all readings
    static std::shared_ptr<const Models> plain();  // of those without open interest and accounts
    using Rows = std::vector<const float*>;          // of all coins looked at in one hour, kReadings numbers each
    // A day's move of each beyond the market, in daily volatilities of the coin: what the trees say of it and what the
    // networks say, which see each coin among the others. The two together are the forecast.
    std::vector<double> trees(const Rows& rows, const Mind& mind) const;
    std::vector<double> networks(const Rows& rows, const Mind& mind) const;
    std::vector<double> forecast(const Rows& rows) const;  // as they were fitted
    // One hour's lesson. `became`: what became of its coins, in usual sizes, NaN where it is not known.
    void teachTrees(int hours, const Rows& rows, const std::vector<float>& became, Mind& mind) const;  // those that forecast so many hours
    void teachNetworks(const Rows& rows, const std::vector<std::vector<float>>& became, Mind& mind) const;  // one for each of outcomes()
    const Mind& fitted() const { return fitted_; }
    std::vector<int> lessons() const;   // the hours over which the trees that learn forecast
    std::vector<int> outcomes() const;  // and those over which the networks do
    std::shared_ptr<const Models> dated(double to) const;  // for the tests: the same as if they had been fitted on the data to another time
    // How open interest and accounts look in one hour, each of their readings put in its usual shape: the middle of the
    // coins and how far they are spread (10-90%), NaN with fewer than 5 coins.
    void look(const Rows& rows, std::vector<float>& middle, std::vector<float>& width) const;
    // How many of them differ (means over many hours) from what they were in every quarter since 2022.
    int odd(const std::vector<double>& middle, const std::vector<double>& width) const;
    size_t readings() const { return reading_.size(); }
    size_t looks() const { return look_.size(); }
    double learnedTo() const { return learnedTo_; }  // unix seconds: the end of the data they learned from
    uint32_t mark() const { return mark_; }          // tells one set of numbers from another

private:
    struct Group {
        double weight;
        int hours;  // it forecasts; 0: it does not learn
        uint32_t first, last;
    };
    struct Output {  // of the networks
        int hours;
        float unit;  // it was fitted in: so many usual sizes
        double weight;
    };
    struct Shape {  // values on the way to a normal shape
        uint8_t reading;
        std::vector<float> x, y;
        double at(double v) const;
    };
    template <class T>
    struct Net {  // where the weights [from][to] of one network are and what is added, layer by layer
        T *a, *ab, *b, *bb, *c, *cb;
    };
    struct Pass;   // the numbers between the layers
    void begin();  // nothing learned yet
    template <class T>
    Net<T> net(T* all, size_t which) const;
    size_t netSize() const;
    std::vector<float> seen(const Rows& rows) const;
    void run(const Net<const float>& n, const std::vector<float>& seen, size_t rows, Pass& pass) const;
    std::vector<uint8_t> reading_;  // which of the readings each input is
    Trees trees_;
    std::vector<Group> groups_;
    std::vector<Shape> same_;       // readings that are the same for all coins of an hour: seen in their usual shape,
    std::vector<uint8_t> own_;      // the others by their place among the coins of the hour
    std::vector<Output> outputs_;
    size_t nets_ = 0, h1_ = 0, h2_ = 0;
    Mind fitted_;
    std::vector<Shape> look_;       // the readings of open interest and accounts
    std::vector<float> usual_;      // of these, by quarter: the lowest middles, the highest, the narrowest spreads, the widest
    double learnedTo_ = 0;
    uint32_t mark_ = 0;
};

struct Engines {
    std::shared_ptr<const Models> full, plain;  // with open interest and accounts, and without
    static Engines builtin() { return {Models::full(), Models::plain()}; }
    explicit operator bool() const { return full && plain; }
};

// Do Bybit's open interest and accounts look like the numbers the models learned from? Judged on the last kBack days.
struct Crowd {
    bool used = false;
    double known = 0;  // share of the coins it looks at that have them
    double alike = 0;  // correlation of the forecasts with them and without
    int odd = 0;       // readings that look different from every quarter since 2022
};

// How the coins moved together in the days before 00:00 UTC of one day: between those looked at then.
struct Together {
    std::vector<size_t> coin;                     // of the market
    std::shared_ptr<const std::vector<float>> c;  // coin.size() squared, zero on the diagonal; Memory keeps the same ones
};

// The forecasts of every decision worked out again: hourly, from 00:00 UTC kBack days before today to now.
struct Forecasts {
    std::vector<std::vector<float>> full, plain;  // [coin][decision], in daily volatilities of the coin over a day; NaN: none
    Crowd crowd;
    std::vector<Together> days;                   // from each 00:00 on
    size_t made = 0;                              // decisions forecast this time, the others were remembered
    uint32_t steps = 0;                           // so many times the networks have learned since they were fitted
};
inline size_t decisions(const Market& m) { return m.hours() - static_cast<size_t>((kDays - kBack) * 24) + 1; }

// What it keeps from one decision to the next: forecasts, as they were made at the time, what the models have learned, and each
// day's correlations.
class Memory {
public:
    // `path`: where forecasts and models are kept while the app does not run; empty: nowhere.
    explicit Memory(std::string path = {}) : path_(std::move(path)) {}
    size_t size() const { return made_.size(); }
    const Mind& mind(bool full) const { return minds_[full ? 0 : 1]; }

private:
    friend std::shared_ptr<const Forecasts> forecasts(const Market&, const Engines&, Memory&, const std::string&, bool, const std::atomic<bool>*,
                                                      const std::function<void(double)>&);
    struct Made {
        std::vector<uint16_t> coin;       // of names_
        std::vector<float> full, plain;
        std::vector<float> middle, width; // Models::look
        float known = 0;                  // share of the coins that have open interest and accounts
    };
    struct Day {
        std::vector<std::string> coins;
        std::shared_ptr<const std::vector<float>> c;
    };
    void load(const Engines& engines);
    void save() const;
    uint16_t number(const std::string& base);

    std::string path_, of_;               // where, and whose: the exchange's address and the models
    bool loaded_ = false;
    std::vector<std::string> names_;
    std::map<std::string, uint16_t> numbers_;
    std::map<long, Made> made_;           // by the hour of the decision, since 1970
    std::array<Mind, 2> minds_;           // of the models with open interest and accounts, and of those without: as of the last hour in made_
    std::map<long, Day> days_;
};

// Null when the market's columns do not fit or it was cancelled. `host`: whose numbers these are. `whole`: every coin's last hours came;
// otherwise the forecasts of the last hours are made again next time. `progress`: how much of the work is done, 0 to 1.
std::shared_ptr<const Forecasts> forecasts(const Market& m, const Engines& engines, Memory& memory, const std::string& host = {}, bool whole = true,
                                           const std::atomic<bool>* cancel = nullptr, const std::function<void(double)>& progress = {});

struct Limits {
    double targetVol = 0.40;   // yearly volatility it aims at when the usual is expected of it
    double maxGross = 5.0;     // cap on sum(|w|)
    double maxWeight = 0.25;   // cap on one coin
    double maxShort = 0.05;    // cap on a short in a coin other than BTC and ETH when 100 coins are traded; it shrinks with the root of their number
    // Over maxGross every position is cut alike. With this, a price on every dollar held rises while it wants more than
    // maxGross and falls while it wants less, so that what earns least for its size goes first: so many usual forecasts an
    // hour for each 100% over it (0: no price).
    double pricePace = 0;
};
inline constexpr double kMaxVol = 0.80;   // the level "Max": the caps grow up to it, and from it on there is the price
inline constexpr double kMostVol = 1.20;  // the level above it, "Extreme": half again its risk under the same caps
// The same at another risk.
Limits limitsFor(double targetVol);

struct Decision {
    std::vector<double> weights;   // per coin of the market: daily book and engine, sized
    std::vector<double> vol;       // daily volatility, NaN when not known
    std::vector<double> forecast;  // over a day beyond the market (0.01 is 1%), NaN when it is not traded
    double expected = 0;           // what it expects of its positions for a day over the risk of a day
    double risk = 1;               // so much of its usual risk it takes
    double price = 0;              // on every dollar held for a day, as a share of a usual forecast (Limits::pricePace)
    int forecasts = 0;             // coins forecast now
    std::vector<double> gross;     // of each decision worked out again
};
// `book`: the daily book's weights at normal risk on each of the last kBack + 1 days, today's last: [day][coin].
Decision decide(const Market& m, const Forecasts& f, const std::vector<std::vector<double>>& book, const Limits& limits);

// For the tests: each coin's readings at the decision (none when it is not looked at).
std::vector<std::vector<float>> readingsNow(const Market& m);
const char* readingName(size_t i);

}  // namespace cw::learned
