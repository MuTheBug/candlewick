// Which trader holds which symbol.
#pragma once

#include <map>
#include <mutex>
#include <set>
#include <string>

namespace cw {

enum class TraderRole { Auto, Odds, Gainers, Echo, Flow };
// "Auto Trader", "Odds trader", "Gainers trader", "Echo trader" (auto/echo_trader.hpp) or "Strategy" (auto/flow_trader.hpp)
const char* traderName(TraderRole role);

// The symbols each trader has a trade open on, shared by the two traders so
// neither manages, adopts or trades over the other's positions.
class SymbolClaims {
public:
    void set(TraderRole who, std::set<std::string> symbols);
    void add(TraderRole who, const std::string& symbol);
    bool heldByOther(TraderRole me, const std::string& symbol) const;

private:
    mutable std::mutex mu_;
    std::map<int, std::set<std::string>> held_;
};

}  // namespace cw
