// The learned engines: the larger part of the strategy (strategy/PROTOCOL10.md and PROTOCOL13.md). Every 4 hours two of
// them forecast what each of the 100 most traded coins will do beyond the market over the next half day to two days, and
// the mean of the two counts. The first is six models of boosted trees. The second learned from twice as many coins; it
// also sees what a coin did beyond what its peers explain, its open interest and how many accounts are long, and asks four
// small networks besides its trees. Both were fitted in Python on the past of every coin (strategy/learn.py, learn2.py)
// and come with the app as plain numbers.
//
// The second engine learned open interest and accounts from Binance's numbers. At each decision Bybit's are held against
// those; when they do not look alike, a second engine that was fitted without them takes its place.
//
// The daily book of auto/flow.hpp and the forecasts then go through one optimiser: a position moves only when what is
// expected of it pays for the trade. Each has half the say, but the book is put into the engines' units by what their bets
// make in the first hour after each decision, which leaves it about a third of the risk. That is how it was tested.
//
// A port of strategy/appengine2.py; tests check it against the Python. It remembers nothing: at each decision it works
// out the last 90 days again from 200 days of candles.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "auto/flow.hpp"

namespace cw::learned {

inline constexpr int kHours = 4800;     // hourly candles it reads: 200 days
inline constexpr int kBar = 4;          // hours between decisions: 00:00, 04:00, ... UTC
inline constexpr int kReplay = 540;     // decisions it works out again: 90 days
inline constexpr int kTop = 100;        // coins it forecasts, by turnover
inline constexpr int kWide = 200;       // coins the second engine compares them with
inline constexpr double kWideTurnover = 3e6;  // at least this much a day, USDT (the kTop: flow::Params::minTurnover)
inline constexpr int kMinAge = 14;      // days listed before it looks at a coin
inline constexpr size_t kInputs = 51;   // what the first engine sees of a coin
inline constexpr size_t kPeers = 11;    // what the second sees besides: the coin against its peers,
inline constexpr size_t kCrowd = 25;    // its open interest and how many accounts are long
inline constexpr size_t kPlain = kInputs + kPeers;  // the one without the latter
inline constexpr size_t kInputs2 = kPlain + kCrowd;
inline constexpr int kCrowdHours = 3600;  // the hours of these it looks back on: 150 days

// One coin's hours, oldest first; the last one closed at the decision. NaN where nothing is known.
struct Coin {
    std::string base;
    std::vector<float> close, high, low, turnover;  // kHours
    std::vector<float> funding;                     // kHours: the rate paid as the hour ended, else 0
    std::vector<float> interest, accounts;          // kHours: open interest in coins, and accounts long for each one short, as the hour ended
    std::vector<float> premium;                     // kHours / kBar: the premium index, mean of open, high, low and close
    long known = 0;                                 // the hours before this one (since 1970) are complete
    long crowdKnown = 0;                            // the same of interest and accounts
    // For each day (UTC) from that of the first hour on, from what was known when the day began:
    std::vector<char> member;                       // one of the kTop
    std::vector<char> wide;                         // one of the kWide
    std::vector<double> adv;                        // median daily turnover of 30 days
    double listed = 0;                              // unix seconds
};

struct Market {
    double at = 0;  // the decision, unix seconds
    std::vector<Coin> coins;
};

// Boosted trees, one after the other.
class Trees {
public:
    struct Node {
        uint8_t input, flags;  // flags: 1 a missing value goes left; the rest / 2: 1 zero is missing, 2 NaN is
        int8_t left, right;    // a node, or ~leaf
        float threshold;
    };
    double sum(uint32_t first, uint32_t last, const float* x) const;
    uint32_t size() const { return static_cast<uint32_t>(trees_.size()); }
    bool add(const std::string& bytes, size_t& at, size_t end, size_t inputs);  // one more, from its bytes; false when it cannot be

private:
    struct Tree {
        uint32_t node, leaf, leaves;
    };
    std::vector<Node> nodes_;
    std::vector<float> leaves_;
    std::vector<Tree> trees_;
};

// The first engine's six models. Read from numbers written by strategy/learn.py.
class Model {
public:
    static std::shared_ptr<const Model> parse(const std::string& bytes);  // null when damaged or made for other inputs
    static std::shared_ptr<const Model> builtin();
    // A day's move beyond the market, in daily volatilities of the coin.
    double forecast(const float* inputs) const;
    double learnedTo() const { return learnedTo_; }  // unix seconds: the end of the data it learned from

private:
    struct Group {
        double factor;
        uint32_t first, last;
    };
    Trees trees_;
    std::vector<Group> groups_;
    double learnedTo_ = 0;
};

// The second engine's six models and four networks. Read from numbers written by strategy/learn2.py.
class Second {
public:
    static std::shared_ptr<const Second> parse(const std::string& bytes);
    static std::shared_ptr<const Second> builtin();  // of kInputs2 inputs
    static std::shared_ptr<const Second> plain();    // of the first kPlain
    // The same forecast for all coins of one decision at once (the networks see each among the others): rows of inputs().
    // `shapes` gets each known value of the last kCrowd inputs as the networks see it, input by input.
    std::vector<double> forecast(const std::vector<const float*>& rows, std::vector<std::vector<float>>* shapes = nullptr) const;
    // How many of the last kCrowd inputs look different from what they were in every quarter since 2022.
    int odd(std::vector<std::vector<float>>& shapes) const;
    size_t inputs() const { return knots_.size(); }
    double learnedTo() const { return learnedTo_; }

private:
    struct Group {
        bool beyond;  // forecasts the move beyond the peers, the others the move beyond the market
        double factor;
        uint32_t first, last;
    };
    struct Knots {
        std::vector<float> x, y;
    };
    struct Net {
        std::vector<float> a, ab, b, bb, c, cb;  // weights [from][to] and what is added, layer by layer
    };
    Trees trees_;
    std::vector<Group> groups_;
    std::vector<Knots> knots_;   // per input: values on the way to a normal shape
    std::vector<uint8_t> own_;   // the inputs that differ between the coins of an hour: also seen by their rank
    std::vector<Net> nets_;
    std::vector<float> usual_;   // of the last kCrowd, by quarter: the lowest medians, the highest, the narrowest spreads (10-90%), the widest
    size_t share_ = 0, h1_ = 0, h2_ = 0;
    double learnedTo_ = 0;
};

struct Engines {
    std::shared_ptr<const Model> first;
    std::shared_ptr<const Second> second, plain;  // with open interest and accounts, and without
    static Engines builtin() { return {Model::builtin(), Second::builtin(), Second::plain()}; }
    explicit operator bool() const { return first && second && plain; }
};

// Do Bybit's open interest and accounts look like the numbers the second engine learned from? Judged on the last 90 days.
struct Crowd {
    bool used = false;
    double known = 0;  // share of the coins it looks at that have them
    double alike = 0;  // correlation of the forecasts with them and without
    int odd = 0;       // inputs that look different from every quarter since 2022
};

struct Decision {
    std::vector<double> weights;   // per coin of the market: daily book and engines, sized to the target volatility
    std::vector<double> vol;       // daily volatility, NaN when not known
    std::vector<double> forecast;  // over a day beyond the market (0.01 is 1%), NaN when not one of the kTop
    double engineScale = 0, scale = 0;  // what makes of the forecasts alone, and of the whole, the target volatility
    int forecasts = 0;             // coins forecast now
    Crowd crowd;
};
// `book`: the daily book's weights at each of the last kReplay + 1 decisions, [decision][coin].
Decision decide(const Market& m, const std::vector<std::vector<double>>& book, const Engines& engines, const flow::Params& prm);

// For the tests: each coin's inputs at the last decision (kInputs numbers, or kInputs2 of the second engine; none when it
// is not one of the coins that engine looks at), and the forecasts of the first engine, the second and the one without
// open interest at the last decision, NaN where there is none.
std::vector<std::vector<float>> inputsNow(const Market& m, bool second);
std::array<std::vector<double>, 3> forecastsNow(const Market& m, const Engines& engines);
const char* inputName(size_t i);

}  // namespace cw::learned
