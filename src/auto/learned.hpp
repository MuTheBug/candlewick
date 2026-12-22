// The learned engine: the other half of the strategy (strategy/PROTOCOL10.md). Every 4 hours six
// models of boosted trees forecast what each of the 100 most traded coins will do beyond the
// market over the next half day to two days. They were fitted in Python on the past of every coin
// (strategy/learn.py) and come with the app as plain numbers. A position moves only when its
// forecast beats 1.5 times the cost of the trade. Half the risk goes to the daily book of
// auto/flow.hpp and half to this one.
//
// A port of strategy/appengine.py; tests check it against the Python. It remembers nothing: at each
// decision it works out the last 90 days again from 200 days of candles.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "auto/flow.hpp"

namespace cw::learned {

inline constexpr int kHours = 4800;    // hourly candles it reads: 200 days
inline constexpr int kBar = 4;         // hours between decisions: 00:00, 04:00, ... UTC
inline constexpr int kReplay = 540;    // decisions it works out again: 90 days
inline constexpr int kTop = 100;       // coins it forecasts, by turnover
inline constexpr int kMinAge = 14;     // days listed before it looks at a coin
inline constexpr size_t kInputs = 51;  // what the models see of a coin

// One coin's hours, oldest first; the last one closed at the decision. NaN where nothing is known.
struct Coin {
    std::string base;
    std::vector<float> close, high, low, turnover;  // kHours
    std::vector<float> funding;                     // kHours: the rate stamped as the hour began, else 0
    std::vector<float> premium;                     // kHours / kBar: the premium index, mean of open, high, low and close
    long known = 0;                                 // the hours before this one (since 1970) are complete
    // For each day (UTC) from that of the first hour on, from what was known when the day began:
    std::vector<char> member;                       // one of the kTop
    std::vector<double> adv;                        // median daily turnover of 30 days
    double listed = 0;                              // unix seconds
};

struct Market {
    double at = 0;  // the decision, unix seconds
    std::vector<Coin> coins;
};

// The six models. Read from numbers written by strategy/learn.py.
class Model {
public:
    static std::shared_ptr<const Model> parse(const std::string& bytes);  // null when damaged or made for other inputs
    static std::shared_ptr<const Model> builtin();
    // A day's move beyond the market, in daily volatilities of the coin.
    double forecast(const float* inputs) const;
    double learnedTo() const { return learnedTo_; }  // unix seconds: the end of the data it learned from

private:
    struct Node {
        uint8_t input, flags;  // flags: 1 a missing value goes left; the rest / 2: 1 zero is missing, 2 NaN is
        int8_t left, right;    // a node, or ~leaf
        float threshold;
    };
    struct Tree {
        uint32_t node, leaf, leaves;
    };
    struct Group {
        double factor;
        uint32_t first, last;
    };
    std::vector<Node> nodes_;
    std::vector<float> leaves_;
    std::vector<Tree> trees_;
    std::vector<Group> groups_;
    double learnedTo_ = 0;
};

struct Decision {
    std::vector<double> weights;   // per coin of the market: half daily book, half engine, sized to the target volatility
    std::vector<double> vol;       // daily volatility, NaN when not known
    std::vector<double> forecast;  // over a day beyond the market (0.01 is 1%), NaN when not one of the kTop
    std::vector<double> engine;    // the engine's own positions before they are sized
    double engineScale = 0, scale = 0;
    int forecasts = 0;             // coins forecast now
};
// `book`: the daily book's weights at each of the last kReplay + 1 decisions, [decision][coin].
Decision decide(const Market& m, const std::vector<std::vector<double>>& book, const Model& model, const flow::Params& prm);

// For the tests: a coin's inputs at the last decision (kInputs numbers; empty when it is not one of the kTop).
std::vector<float> inputsNow(const Market& m, size_t coin);
const char* inputName(size_t i);

}  // namespace cw::learned
