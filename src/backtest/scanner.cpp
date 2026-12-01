#include "backtest/scanner.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "backtest/library.hpp"
#include "bybit/rest.hpp"
#include "core/util.hpp"

namespace cw::bt {

using json = nlohmann::json;

const PairResult* ScanResult::find(const std::string& symbol) const {
    for (const auto& p : pairs)
        if (p.symbol == symbol) return &p;
    return nullptr;
}

double kellyRiskPct(const Result& r, double fraction, double capPct) {
    if (r.trades.size() < 5) return 0;
    double sum = 0, sumSq = 0;
    for (const auto& t : r.trades) {
        sum += t.r;
        sumSq += t.r * t.r;
    }
    double n = static_cast<double>(r.trades.size());
    double mean = sum / n, meanSq = sumSq / n;
    if (mean <= 0 || meanSq <= 0) return 0;
    double kelly = mean / meanSq;  // growth-optimal share of equity to risk per trade
    return std::clamp(kelly * fraction * 100.0, 0.0, capPct);
}

namespace {

std::string statsText(const Stats& s) {
    std::ostringstream o;
    o << s.trades << " trades, net " << (s.netPct >= 0 ? "+" : "") << fmt(s.netPct, 1) << "%, max DD "
      << fmt(s.maxDrawdownPct, 1) << "%, win " << fmt(s.winRate, 0) << "%";
    return o.str();
}

std::string scanSystemPrompt() {
    return "You are the portfolio manager of an automated crypto trading system. A backtesting engine has tested "
           "rule-based strategies on several Bybit USDT perpetuals: each pair's best strategy was chosen on a "
           "development period, checked against a luck bar from shuffled prices and against nudged settings, and "
           "then tested on an untouched holdout. Only validated pairs can be traded at all. You receive those "
           "results, live market stats and recent news headlines. Decide which pairs are worth trading NOW: "
           "favour clear passes, enough liquidity, and no "
           "threatening news (delistings, hacks, maintenance, regulatory actions, extreme events). Give each pair "
           "a weight between 0 and 1.5 for how much of the normal risk it deserves. You may also propose ONE "
           "improved strategy for up to three pairs in the engine's JSON format; it will be backtested like the "
           "others. Base everything on the data given; say plainly when news is unclear. Write reasons for a "
           "learner: short and concrete.";
}

std::string scanSchema(const std::vector<std::string>& symbols, const std::vector<std::string>& ids) {
    json pick = {{"type", "object"},
                 {"properties",
                  {{"symbol", {{"type", "string"}, {"enum", symbols}}},
                   {"trade", {{"type", "boolean"}}},
                   {"weight", {{"type", "number"}}},
                   {"reason", {{"type", "string"}}}}},
                 {"required", {"symbol", "trade", "weight", "reason"}},
                 {"additionalProperties", false}};
    json proposal = {{"type", "object"},
                     {"properties", {{"symbol", {{"type", "string"}, {"enum", symbols}}}, {"strategy", specSchema(ids)}}},
                     {"required", {"symbol", "strategy"}},
                     {"additionalProperties", false}};
    json schema = {{"type", "object"},
                   {"properties",
                    {{"notes", {{"type", "string"}}},
                     {"picks", {{"type", "array"}, {"items", pick}}},
                     {"strategies", {{"type", "array"}, {"items", proposal}}}}},
                   {"required", {"notes", "picks", "strategies"}},
                   {"additionalProperties", false}};
    return schema.dump();
}

}  // namespace

ScanResult runScan(const std::string& marketRest, const ScanSettings& s, const ClaudeRequest& aiBase,
                   const std::string& aiName, const std::atomic<bool>* cancel, const Progress& progress) {
    ScanResult out;
    const Timeframe& tf = kTimeframes[static_cast<size_t>(std::clamp(s.tfIndex, 0, 12))];
    out.timeframe = tf.label;
    out.tfIndex = s.tfIndex;
    auto report = [&](const std::string& st, float p) {
        if (progress) progress(st, p);
    };
    auto cancelled = [&] { return cancel && cancel->load(); };

    // 1) Universe.
    report("loading the list of USDT perpetuals...", 0.01f);
    bybit::Rest rest(marketRest);
    std::string err;
    auto tickers = rest.tickers(Category::Linear, &err);
    auto instruments = rest.instruments(Category::Linear, &err);
    if (tickers.empty() || instruments.empty()) {
        out.error = "could not load market list: " + err;
        return out;
    }
    std::map<std::string, Instrument> insMap;
    for (auto& i : instruments) insMap[i.symbol] = i;
    std::vector<Ticker> universe;
    if (!s.symbols.empty()) {
        for (const auto& sym : s.symbols)
            for (const auto& t : tickers)
                if (t.symbol == sym && insMap.count(sym)) universe.push_back(t);
    } else {
        for (const auto& t : tickers) {
            if (t.symbol.size() < 5 || t.symbol.substr(t.symbol.size() - 4) != "USDT") continue;
            if (!insMap.count(t.symbol)) continue;
            if (s.cryptoOnly && !insMap[t.symbol].isCrypto()) continue;
            if (t.turnover24h < s.minTurnoverMillions * 1e6) continue;
            universe.push_back(t);
        }
        std::sort(universe.begin(), universe.end(), [](const Ticker& a, const Ticker& b) { return a.turnover24h > b.turnover24h; });
        if (static_cast<int>(universe.size()) > s.universe) universe.resize(static_cast<size_t>(s.universe));
    }
    if (universe.empty()) {
        out.error = "no symbols match the filter (lower the turnover minimum or list symbols yourself)";
        return out;
    }

    // 2) Backtest every pair.
    auto lib = libraryStrategies();
    std::map<std::string, std::vector<Candle>> history;
    std::map<std::string, Config> configs;
    bybit::Rest frest(marketRest);
    for (size_t k = 0; k < universe.size(); ++k) {
        if (cancelled()) return out;
        const Ticker& t = universe[k];
        float p = 0.05f + 0.6f * static_cast<float>(k) / universe.size();
        report("backtesting " + t.symbol + " (" + std::to_string(k + 1) + " of " + std::to_string(universe.size()) + ")", p);
        std::string e;
        auto candles = fetchHistory(marketRest, Category::Linear, t.symbol, tf, s.bars, cancel, &e);
        if (candles.size() < std::max<size_t>(500, static_cast<size_t>(s.bars * s.minHistoryShare))) {
            out.warnings.push_back(t.symbol + ": skipped, only " + std::to_string(candles.size()) +
                                   " bars of history (recently listed coins are too risky to judge)");
            continue;
        }
        // Costs for this pair: real funding history, more slippage when thinly traded.
        Config cfg = s.bt;
        cfg.funding = frest.fundingHistory(t.symbol, static_cast<int64_t>(candles.front().t * 1000),
                                           static_cast<int64_t>(candles.back().t * 1000) + 3600000, nullptr);
        if (t.turnover24h < 100e6) cfg.slippagePct = std::max(cfg.slippagePct, 0.05);
        Evaluator ev(candles);
        PairResult pr;
        pr.symbol = t.symbol;
        pr.ins = insMap[t.symbol];
        pr.ticker = t;
        pr.buyHoldPct = buyAndHoldPct(candles, 0, candles.size() - 1);
        size_t week = static_cast<size_t>(7 * 86400 / tf.seconds);
        if (candles.size() > week + 1)
            pr.weekMovePct = (candles.back().c / candles[candles.size() - 1 - week].c - 1.0) * 100.0;
        std::vector<Candidate> cands;
        for (const auto& spec : lib) cands.push_back({spec, run(spec, ev, cfg), 0});
        report("measuring the luck bar for " + t.symbol, p + 0.3f / universe.size());
        pr.luck = luckThreshold(candles, lib, cfg, 5, 1234 + static_cast<unsigned>(k));
        rankCandidates(cands, ev, cfg, pr.luck);
        for (const auto& c : cands)
            if (c.result.passesDev && c.result.beatsLuck) ++pr.checkedCount;
        pr.best = cands.front();  // single best on development data; its holdout decides
        if (std::fabs(pr.weekMovePct) > s.maxWeekMovePct)
            pr.skipReason = "moved " + fmt(pr.weekMovePct, 0) + "% in 7 days (too hot to trust a backtest)";
        configs[t.symbol] = cfg;
        history[t.symbol] = std::move(candles);
        out.pairs.push_back(std::move(pr));
    }
    if (out.pairs.empty()) {
        out.error = "no pair had enough history";
        return out;
    }

    // 3) News.
    if (s.useNews) {
        report("reading crypto news...", 0.68f);
        std::vector<std::string> errs;
        auto all = news::sharedFeed().get(600, &errs);
        for (const auto& e : errs) out.warnings.push_back("news source failed: " + e);
        out.marketNews = news::latest(all, 10);
        for (auto& p : out.pairs) p.news = news::forCoin(all, p.ins.base, 5);
    }
    auto rankPairs = [&] {
        std::stable_sort(out.pairs.begin(), out.pairs.end(), [](const PairResult& a, const PairResult& b) {
            return a.best.result.rankKey * a.aiWeight > b.best.result.rankKey * b.aiWeight;
        });
    };
    rankPairs();

    // 4) AI review.
    if (s.useAi && !cancelled()) {
        report("asking " + aiName + " to review the pairs" + std::string(s.useNews ? " and the news" : "") +
                   "... this can take a few minutes",
               0.72f);
        std::vector<std::string> symbols, ids;
        for (const auto& p : out.pairs) symbols.push_back(p.symbol);
        for (const auto& d : ind::registry()) ids.push_back(d.id);
        std::ostringstream o;
        double now = nowSeconds();
        o << "## Scan on the " << tf.label << " timeframe, " << s.bars << " bars per pair (first 80% development, last 20% holdout; fees, slippage and funding included)\n";
        for (const auto& p : out.pairs) {
            o << "\n### " << p.symbol << "\n";
            o << "Last " << fmt(p.ticker.last, decimalsOf(p.ins.tickSizeStr)) << ", 24h " << fmt(p.ticker.change24hPct, 2)
              << "%, turnover " << fmtCompact(p.ticker.turnover24h) << " USDT, funding " << fmt(p.ticker.fundingRate * 100, 4)
              << "%, buy and hold over the data " << fmt(p.buyHoldPct, 1) << "%\n";
            o << "Strategies passing the development and luck checks: " << p.checkedCount << " of " << lib.size()
              << ". Best: " << p.best.spec.name << "\n  development: " << statsText(p.best.result.train)
              << "\n  holdout: " << statsText(p.best.result.test) << "\n  checks: " << p.best.result.verdict
              << "\n  rules: " << toJson(p.best.spec).dump() << "\n";
            if (!p.skipReason.empty()) o << "  note: " << p.skipReason << "\n";
            if (s.useNews) o << "News mentioning " << p.ins.base << ":\n" << (p.news.empty() ? "- none found\n" : news::toPrompt(p.news, now));
        }
        if (s.useNews && !out.marketNews.empty()) o << "\n## General crypto news\n" << news::toPrompt(out.marketNews, now);
        o << "\n## " << strategyFormatDoc() << "\n\n## Indicator reference\n" << indicatorReference();
        o << "\nChoose up to " << s.picks << " pairs to trade now (trade=true) and give every pair a verdict. "
          << "Propose improved strategies only where you have a concrete idea.\n";
        ClaudeRequest ai = aiBase;
        ai.systemPrompt = scanSystemPrompt();
        ai.jsonSchema = scanSchema(symbols, ids);
        ai.prompt = o.str();
        ai.timeoutSec = std::max(ai.timeoutSec, 480);
        ClaudeResult res = runAi(ai, cancel);
        out.aiCost += res.costUsd;
        out.aiTokens += res.inputTokens + res.outputTokens;
        if (!res.ok) {
            out.warnings.push_back(aiName + " review failed (" + res.error + "); using backtest results only");
        } else {
            out.aiNotes = res.structured.value("notes", std::string());
            for (const auto& pk : res.structured.value("picks", json::array())) {
                std::string sym = pk.value("symbol", "");
                for (auto& p : out.pairs) {
                    if (p.symbol != sym) continue;
                    p.aiKeep = pk.value("trade", true);
                    p.aiWeight = std::clamp(pk.value("weight", 1.0), 0.0, 1.5);
                    p.aiReason = pk.value("reason", "");
                }
            }
            for (const auto& pr : res.structured.value("strategies", json::array())) {
                std::string sym = pr.value("symbol", "");
                auto it = history.find(sym);
                if (it == history.end()) continue;
                std::string e;
                auto spec = parseSpec(pr.value("strategy", json::object()), &e);
                if (!spec) {
                    out.warnings.push_back(aiName + " strategy for " + sym + " skipped: " + e);
                    continue;
                }
                spec->source = aiName;
                report("backtesting " + aiName + "'s strategy for " + sym, 0.9f);
                Evaluator ev(it->second);
                for (auto& p : out.pairs) {
                    if (p.symbol != sym) continue;
                    std::vector<Candidate> two = {p.best, {*spec, run(*spec, ev, configs[sym]), 1}};
                    rankCandidates(two, ev, configs[sym], p.luck);
                    const Candidate& ai = two[0].round == 1 ? two[0] : two[1];
                    if (two[0].round == 1) {
                        out.warnings.push_back(aiName + "'s strategy for " + sym + " beat the built-in best: " + ai.result.verdict);
                        p.best = two[0];
                    } else {
                        out.warnings.push_back(aiName + "'s strategy for " + sym + " did not beat the built-in best: " +
                                               ai.result.verdict);
                    }
                    break;
                }
            }
        }
        rankPairs();
    }

    // 5) Correlations, then pick and size. Two pairs that move together are
    //    really one bet, so only the better one is picked.
    for (size_t i = 0; i < out.pairs.size(); ++i)
        for (size_t j = i + 1; j < out.pairs.size(); ++j) {
            double rho = correlation(history[out.pairs[i].symbol], history[out.pairs[j].symbol]);
            out.correlations[out.pairs[i].symbol][out.pairs[j].symbol] = rho;
            out.correlations[out.pairs[j].symbol][out.pairs[i].symbol] = rho;
        }
    for (auto& p : out.pairs) {
        p.riskPct = kellyRiskPct(p.best.result, s.kellyFraction, s.maxRiskPct) * std::min(1.0, p.aiWeight);
        bool ok = p.best.result.validated && p.aiKeep && p.aiWeight > 0 && p.riskPct > 0 && p.skipReason.empty();
        if (ok) {
            for (const auto& other : out.picks) {
                double rho = out.correlations[p.symbol][other];
                if (rho > s.maxCorrelation) {
                    p.skipReason = "moves with " + other + " (correlation " + fmt(rho, 2) + ")";
                    ok = false;
                    break;
                }
            }
        }
        if (ok && static_cast<int>(out.picks.size()) < s.picks) {
            p.picked = true;
            out.picks.push_back(p.symbol);
        }
    }
    if (out.picks.empty())
        out.warnings.push_back("No pair passed validation" + std::string(s.useAi ? " and the AI review" : "") +
                               ", so nothing is picked to trade. That is an honest result: no edge found.");
    report("done", 1.0f);
    out.finishedAt = nowSeconds();
    return out;
}

Scanner::~Scanner() {
    cancel_ = true;
    if (th_.joinable()) th_.join();
}

void Scanner::start(std::string marketRest, ScanSettings s, ClaudeRequest ai, std::string aiName) {
    if (busy_) return;
    if (th_.joinable()) th_.join();
    busy_ = true;
    cancel_ = false;
    progress_ = 0;
    th_ = std::thread([this, marketRest, s, ai, aiName] {
        ScanResult r = runScan(marketRest, s, ai, aiName, &cancel_, [this](const std::string& st, float p) {
            progress_ = p;
            std::lock_guard lock(mu_);
            status_ = st;
        });
        if (!cancel_) {
            std::lock_guard lock(mu_);
            result_ = std::move(r);
        }
        busy_ = false;
    });
}

std::string Scanner::status() const {
    std::lock_guard lock(mu_);
    return status_;
}

std::optional<ScanResult> Scanner::take() {
    std::lock_guard lock(mu_);
    auto r = std::move(result_);
    result_.reset();
    return r;
}

}  // namespace cw::bt
