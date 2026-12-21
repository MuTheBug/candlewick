#include "auto/claims.hpp"

namespace cw {

const char* traderName(TraderRole role) {
    return role == TraderRole::Odds      ? "Odds trader"
           : role == TraderRole::Gainers ? "Gainers trader"
           : role == TraderRole::Echo    ? "Echo trader"
           : role == TraderRole::Flow    ? "Strategy"
                                         : "Auto Trader";
}

void SymbolClaims::set(TraderRole who, std::set<std::string> symbols) {
    std::lock_guard lock(mu_);
    held_[static_cast<int>(who)] = std::move(symbols);
}

void SymbolClaims::add(TraderRole who, const std::string& symbol) {
    std::lock_guard lock(mu_);
    held_[static_cast<int>(who)].insert(symbol);
}

bool SymbolClaims::heldByOther(TraderRole me, const std::string& symbol) const {
    std::lock_guard lock(mu_);
    for (const auto& [who, set] : held_)
        if (who != static_cast<int>(me) && set.count(symbol)) return true;
    return false;
}

}  // namespace cw
