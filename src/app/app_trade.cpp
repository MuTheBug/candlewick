// Trading panels: order form, order book, watchlist and the bottom tables.
#include <imgui.h>
#include <misc/imgui_stdlib.h>

#include <algorithm>
#include <cmath>

#include "app/app.hpp"

#include "trading/bybit_broker.hpp"
#include "core/log.hpp"
#include "core/util.hpp"

namespace cw {

const Instrument* App::tradeInstrument(const std::string& symbol) const {
    return md_.instrument(Category::Linear, symbol);
}

void App::submitOrder(const OrderRequest& req) {
    const Instrument* ins = tradeInstrument(req.symbol);
    if (!ins) {
        form_.message = "instrument data not loaded yet";
        form_.messageOk = false;
        return;
    }
    if (broker_->isRealMoney() && cfg_.confirmRealOrders) {
        pendingOrder_ = req;
        confirmOrderOpen_ = true;
        return;
    }
    auto b = broker_;
    Instrument insCopy = *ins;
    form_.message = "sending...";
    form_.messageOk = true;
    exec_.post([this, b, req, insCopy] {
        ActionResult r = b->placeOrder(req, insCopy);
        b->refresh();
        postToMain([this, r] {
            form_.message = r.message;
            form_.messageOk = r.ok;
        });
    });
}

void App::closePosition(const std::string& symbol) {
    const Instrument* ins = tradeInstrument(symbol);
    Instrument insCopy = ins ? *ins : Instrument{};
    insCopy.symbol = symbol;
    auto b = broker_;
    exec_.post([b, symbol, insCopy] {
        ActionResult r = b->closePosition(symbol, insCopy);
        if (!r.ok) logError("close " + symbol + ": " + r.message);
        b->refresh();
    });
}

void App::cancelOrder(const std::string& symbol, const std::string& id) {
    auto b = broker_;
    exec_.post([b, symbol, id] {
        ActionResult r = b->cancelOrder(symbol, id);
        if (!r.ok) logError("cancel " + id + ": " + r.message);
        b->refresh();
    });
}

void App::setStops(const std::string& symbol, double sl, double tp) {
    const Instrument* ins = tradeInstrument(symbol);
    if (!ins) {
        logError("instrument data not loaded for " + symbol);
        return;
    }
    Instrument insCopy = *ins;
    auto b = broker_;
    exec_.post([b, symbol, sl, tp, insCopy] {
        ActionResult r = b->setStops(symbol, sl, tp, insCopy);
        if (!r.ok) logError("stops " + symbol + ": " + r.message);
        b->refresh();
    });
}

void App::panicCloseAll() {
    autopilot_.disable("stop-all pressed");
    runner_.stop("stop-all pressed");
    stopAuto("stop-all pressed");
    auto b = broker_;
    std::vector<std::pair<std::string, Instrument>> syms;
    for (const auto& p : b->positions()) {
        const Instrument* ins = tradeInstrument(p.symbol);
        Instrument i = ins ? *ins : Instrument{};
        i.symbol = p.symbol;
        syms.push_back({p.symbol, i});
    }
    auto orders = b->openOrders();
    exec_.post([b, syms, orders] {
        for (const auto& o : orders) b->cancelOrder(o.symbol, o.id);
        for (const auto& [s, ins] : syms) {
            ActionResult r = b->closePosition(s, ins);
            if (!r.ok) logError("close " + s + ": " + r.message);
        }
        b->refresh();
        logWarn("stop-all: autopilot stopped, orders cancelled, positions closed");
    });
}

// ---------------------------------------------------------------------------

void App::drawTradeTab() {
    Account acct = broker_->account();
    ImGui::BeginChild("##tradeScroll", ImVec2(0, 0));

    // Account summary.
    badge(envLabel(cfg_.env), envColor(cfg_.env));
    ImGui::SameLine();
    if (cfg_.env == TradeEnv::Live) ImGui::TextColored(theme::v4(theme::kDown), "real money");
    else ImGui::TextDisabled("%s", cfg_.env == TradeEnv::Paper ? "simulated" : "test funds");
    if (ImGui::BeginTable("##acct", 2, ImGuiTableFlags_SizingStretchProp)) {
        auto row = [](const char* k, const std::string& v, ImU32 col = theme::kText) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextDisabled("%s", k);
            ImGui::TableNextColumn();
            ImGui::TextColored(theme::v4(col), "%s", v.c_str());
        };
        if (acct.valid) {
            row("Equity", fmt(acct.equity, 2) + " USDT");
            row("Available", fmt(acct.available, 2) + " USDT");
            row("Unrealized PnL", (acct.upnl >= 0 ? "+" : "") + fmt(acct.upnl, 2), acct.upnl >= 0 ? theme::kUp : theme::kDown);
        } else {
            row("Account", acct.error.empty() ? "loading..." : "unavailable", theme::kWarn);
        }
        if (cfg_.env == TradeEnv::Paper) {
            auto st = paper_->stats();
            double start = paper_->startingBalance();
            double total = acct.equity - start;
            row("Since start", (total >= 0 ? "+" : "") + fmt(total, 2) + " (" + fmt(start > 0 ? total / start * 100 : 0, 2) + "%)",
                total >= 0 ? theme::kUp : theme::kDown);
            row("Closed trades", std::to_string(st.closedTrades) + "  win rate " +
                                     (st.closedTrades ? fmt(100.0 * st.wins / st.closedTrades, 0) + "%" : "-"));
        }
        ImGui::EndTable();
    }
    if (!acct.error.empty()) ImGui::TextColored(theme::v4(theme::kWarn), "%s", acct.error.c_str());
    // No money to trade with: why, and the fix where there is one.
    if (acct.valid && acct.available < 1 && acct.equity < 1) {
        auto bb = std::dynamic_pointer_cast<BybitBroker>(broker_);
        auto act = [this, bb](bool demo) {
            exec_.post([bb, demo] {
                ActionResult r = demo ? bb->addDemoFunds(100000) : bb->moveFundingToTrading();
                (r.ok ? logInfo(r.message) : logError(r.message));
                bb->refresh();
            });
        };
        if (cfg_.env == TradeEnv::Paper) {
            ImGui::TextColored(theme::v4(theme::kWarn), "Your paper account is empty.");
            if (ImGui::Button("Reset paper account...")) resetPaperOpen_ = true;
        } else if (cfg_.env == TradeEnv::Demo && bb) {
            ImGui::TextColored(theme::v4(theme::kWarn), "Your Bybit Demo account has no USDT. Demo money is free.");
            if (ImGui::Button("Add 100,000 demo USDT")) act(true);
        } else if (cfg_.env == TradeEnv::Testnet) {
            ImGui::TextWrapped("Your Bybit Testnet account has no USDT. Request free test coins on testnet.bybit.com (Assets).");
        } else if (bb && acct.funding >= 0.01) {
            ImGui::TextWrapped("Your %s USDT is in the Funding wallet; only the Unified Trading account can trade.",
                               fmt(acct.funding, 2).c_str());
            if (ImGui::Button(("Move " + fmt(acct.funding, 2) + " USDT to trading").c_str())) act(false);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Needs the API key's Account Transfer permission; or use the Bybit app: Assets, Transfer.");
        } else {
            ImGui::TextWrapped("Your Bybit trading account has no USDT. Deposit USDT, or move it to the Unified Trading "
                               "account (Bybit app: Assets, Transfer).");
        }
    } else if (acct.valid && acct.available < 1) {
        // Money in the account, none of it free: what Bybit holds it with.
        int open = static_cast<int>(broker_->positions().size());
        for (const auto& o : broker_->openOrders()) open += o.reduceOnly ? 0 : 1;
        const HeldReason why = heldReason(acct, open);
        if (!why.title.empty()) {
            ImGui::TextColored(theme::v4(theme::kWarn), "%s", why.title.c_str());
            ImGui::TextWrapped("%s", why.text.c_str());
        }
    }
    ImGui::Separator();

    if (md_.category() != Category::Linear) {
        ImGui::TextWrapped("Trading is available on USDT perpetuals. You are viewing the %s chart.",
                           categoryLabel(md_.category()));
        if (ImGui::Button("Switch to USDT Perpetual")) {
            std::string sym = md_.symbol();
            if (sym.size() > 3 && sym.substr(sym.size() - 3) == "USD") sym += "T";
            changeSeries(Category::Linear, sym, md_.tfIndex());
        }
        ImGui::EndChild();
        return;
    }

    const std::string sym = md_.symbol();
    const Instrument* ins = md_.currentInstrument();
    double last = md_.lastPrice();
    if (!ins || last <= 0) {
        ImGui::TextDisabled("Waiting for %s market data...", sym.c_str());
        ImGui::EndChild();
        return;
    }
    const int pd = decimalsOf(ins->tickSizeStr);
    const int qd = decimalsOf(ins->qtyStepStr);
    char pfmt[16];
    std::snprintf(pfmt, sizeof(pfmt), "%%.%df", pd);
    if (form_.symbol != sym) {
        form_.symbol = sym;
        form_.price = last;
        form_.sl = form_.tp = 0;
        form_.message.clear();
        form_.leverage = std::min(form_.leverage, static_cast<int>(ins->maxLeverage));
    }

    // Side.
    float w = ImGui::GetContentRegionAvail().x;
    bool buy = form_.side == 0;
    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(buy ? theme::kUp : IM_COL32(34, 41, 53, 255)));
    if (ImGui::Button("Buy / Long", ImVec2(w / 2 - 3, 0))) form_.side = 0;
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 6);
    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(!buy ? theme::kDown : IM_COL32(34, 41, 53, 255)));
    if (ImGui::Button("Sell / Short", ImVec2(w / 2 - 3, 0))) form_.side = 1;
    ImGui::PopStyleColor();

    ImGui::RadioButton("Market", &form_.type, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Limit", &form_.type, 1);

    if (form_.type == 1) {
        ImGui::SetNextItemWidth(w - 70);
        ImGui::InputDouble("##price", &form_.price, ins->tickSize, ins->tickSize * 10, pfmt);
        ImGui::SameLine();
        if (ImGui::Button("Last")) form_.price = last;
        ImGui::SameLine();
        ImGui::TextDisabled("price");
    }
    double refPrice = form_.type == 1 && form_.price > 0 ? form_.price : last;

    // Size.
    ImGui::SetNextItemWidth(w - 90);
    ImGui::InputDouble("##size", &form_.size, 0, 0, form_.sizeInUsdt ? "%.2f" : "%.6f");
    ImGui::SameLine();
    std::string unit = form_.sizeInUsdt ? "USDT" : ins->base;
    if (ImGui::Button((unit + "##unit").c_str(), ImVec2(80, 0))) {
        form_.size = form_.sizeInUsdt ? form_.size / refPrice : form_.size * refPrice;
        form_.sizeInUsdt = !form_.sizeInUsdt;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Switch between size in USDT (notional) and in %s", ins->base.c_str());
    const double pcts[] = {0.1, 0.25, 0.5, 1.0};
    const char* plabels[] = {"10%", "25%", "50%", "100%"};
    for (int i = 0; i < 4; ++i) {
        if (i) ImGui::SameLine(0, 4);
        if (ImGui::Button(plabels[i], ImVec2((w - 12) / 4, 0))) {
            double notional = std::max(0.0, acct.available) * form_.leverage * pcts[i] * 0.98;
            form_.size = form_.sizeInUsdt ? notional : notional / refPrice;
        }
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Share of available margin x leverage");

    int maxLev = std::max(1, static_cast<int>(ins->maxLeverage));
    ImGui::SetNextItemWidth(w - 80);
    ImGui::SliderInt("Leverage", &form_.leverage, 1, std::min(maxLev, 100), "%dx");

    // Stops.
    bool isLong = form_.side == 0;
    auto stopRow = [&](const char* name, bool* use, double* value, bool lossSide) {
        ImGui::PushID(name);
        ImGui::Checkbox(name, use);
        if (*use) {
            if (*value <= 0) *value = roundToStep(refPrice * (lossSide == isLong ? 0.98 : 1.02), ins->tickSize);
            ImGui::SameLine(120);
            ImGui::SetNextItemWidth(w - 120 - 100);
            ImGui::InputDouble("##v", value, 0, 0, pfmt);
            ImGui::SameLine();
            double pct = (*value - refPrice) / refPrice * 100;
            ImGui::TextColored(theme::v4(lossSide ? theme::kDown : theme::kUp), "%+.2f%%", pct);
            const double opts[] = {0.5, 1, 2, 5};
            ImGui::Dummy(ImVec2(112, 0));
            for (int i = 0; i < 4; ++i) {
                ImGui::SameLine(0, 4);
                char b[16];
                std::snprintf(b, sizeof(b), "%g%%", opts[i]);
                if (ImGui::SmallButton(b)) {
                    double dir = (lossSide == isLong) ? -1 : 1;
                    *value = roundToStep(refPrice * (1 + dir * opts[i] / 100), ins->tickSize);
                }
            }
        }
        ImGui::PopID();
    };
    stopRow("Stop-loss", &form_.useSl, &form_.sl, true);
    stopRow("Take-profit", &form_.useTp, &form_.tp, false);
    ImGui::Checkbox("Reduce-only", &form_.reduceOnly);

    // Estimate.
    double qty = form_.sizeInUsdt ? form_.size / refPrice : form_.size;
    qty = floorToStep(qty, ins->qtyStep);
    double notional = qty * refPrice;
    double margin = notional / std::max(1, form_.leverage);
    double fee = notional * 0.00055;
    ImGui::TextDisabled("Qty %s %s   Value %s   Margin %s   Fee ~%s", fmt(qty, qd).c_str(), ins->base.c_str(),
                        fmt(notional, 2).c_str(), fmt(margin, 2).c_str(), fmt(fee, 2).c_str());
    if (form_.useSl && form_.sl > 0 && acct.valid && acct.equity > 0) {
        double risk = qty * std::fabs(refPrice - form_.sl);
        ImGui::TextDisabled("Loss at stop: %s USDT (%s%% of equity)", fmt(risk, 2).c_str(),
                            fmt(risk / acct.equity * 100, 2).c_str());
    }

    ImGui::PushStyleColor(ImGuiCol_Button, theme::v4(isLong ? theme::kUp : theme::kDown));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::v4(isLong ? IM_COL32(60, 214, 150, 255) : IM_COL32(255, 105, 105, 255)));
    ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(IM_COL32(10, 12, 16, 255)));
    std::string btn = std::string(isLong ? "Buy / Long " : "Sell / Short ") + sym;
    ImGui::PushFont(fonts_.bold, 0.0f);
    bool place = ImGui::Button(btn.c_str(), ImVec2(-1, ImGui::GetFrameHeight() * 1.4f));
    ImGui::PopFont();
    ImGui::PopStyleColor(3);
    if (place) {
        OrderRequest req;
        req.symbol = sym;
        req.side = isLong ? Side::Buy : Side::Sell;
        req.type = form_.type == 0 ? OrderType::Market : OrderType::Limit;
        req.qty = qty;
        req.price = form_.price;
        req.leverage = form_.leverage;
        req.stopLoss = form_.useSl && !form_.reduceOnly ? form_.sl : 0;
        req.takeProfit = form_.useTp && !form_.reduceOnly ? form_.tp : 0;
        req.reduceOnly = form_.reduceOnly;
        req.tag = "manual";
        if (qty <= 0) {
            form_.message = "size is zero after rounding to the " + ins->qtyStepStr + " step";
            form_.messageOk = false;
        } else {
            submitOrder(req);
        }
    }
    if (!form_.message.empty())
        ImGui::TextColored(theme::v4(form_.messageOk ? theme::kTextDim : theme::kDown), "%s", form_.message.c_str());

    // Position on this symbol.
    for (const auto& p : broker_->positionsFor(sym)) {
        ImGui::SeparatorText("Position");
        ImGui::TextColored(theme::v4(p.size > 0 ? theme::kUp : theme::kDown), "%s %s %s", p.size > 0 ? "LONG" : "SHORT",
                           fmt(std::fabs(p.size), qd).c_str(), ins->base.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("@ %s  %sx", fmt(p.entry, pd).c_str(), fmt(p.leverage, 0).c_str());
        ImGui::Text("PnL");
        ImGui::SameLine();
        ImGui::TextColored(theme::v4(p.upnl >= 0 ? theme::kUp : theme::kDown), "%s%s USDT", p.upnl >= 0 ? "+" : "",
                           fmt(p.upnl, 2).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("SL %s  TP %s", p.stopLoss > 0 ? fmt(p.stopLoss, pd).c_str() : "-",
                            p.takeProfit > 0 ? fmt(p.takeProfit, pd).c_str() : "-");
        if (ImGui::Button("Close position")) closePosition(sym);
        ImGui::SameLine();
        if (ImGui::Button("Edit stops")) {
            stopsSymbol_ = sym;
            stopsSl_ = p.stopLoss;
            stopsTp_ = p.takeProfit;
            stopsOpen_ = true;
        }
    }
    ImGui::EndChild();
}

void App::drawBookTab() {
    const Instrument* ins = md_.currentInstrument();
    int pd = ins ? decimalsOf(ins->tickSizeStr) : 2;
    auto asks = md_.asks(14);
    auto bids = md_.bids(14);
    double maxSize = 0;
    for (auto& l : asks) maxSize = std::max(maxSize, l.size);
    for (auto& l : bids) maxSize = std::max(maxSize, l.size);
    float w = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto row = [&](const BookLevel& l, bool ask) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        float h = ImGui::GetTextLineHeight();
        float bar = maxSize > 0 ? static_cast<float>(l.size / maxSize) * w : 0;
        dl->AddRectFilled(ImVec2(p.x + w - bar, p.y), ImVec2(p.x + w, p.y + h), ask ? IM_COL32(240, 82, 82, 40) : IM_COL32(38, 194, 129, 40));
        ImGui::TextColored(theme::v4(ask ? theme::kDown : theme::kUp), "%s", fmt(l.price, pd).c_str());
        std::string s = fmtCompact(l.size);
        ImGui::SameLine(w - ImGui::CalcTextSize(s.c_str()).x);
        ImGui::TextUnformatted(s.c_str());
    };
    ImGui::PushFont(fonts_.mono, 0.0f);
    ImGui::TextDisabled("Price");
    ImGui::SameLine(w - ImGui::CalcTextSize("Size").x);
    ImGui::TextDisabled("Size");
    for (auto it = asks.rbegin(); it != asks.rend(); ++it) row(*it, true);
    if (!asks.empty() && !bids.empty()) {
        double spread = asks.front().price - bids.front().price;
        ImGui::PushFont(fonts_.bold, 0.0f);
        ImGui::Text("%s", fmt(md_.lastPrice(), pd).c_str());
        ImGui::PopFont();
        ImGui::SameLine();
        ImGui::TextDisabled("spread %s", fmt(spread, pd).c_str());
    } else {
        ImGui::TextDisabled("waiting for order book...");
    }
    for (const auto& l : bids) row(l, false);
    ImGui::PopFont();

    ImGui::SeparatorText("Recent trades");
    ImGui::BeginChild("##trades", ImVec2(0, 0));
    ImGui::PushFont(fonts_.mono, 0.0f);
    for (const auto& t : md_.trades()) {
        ImGui::TextColored(theme::v4(t.buy ? theme::kUp : theme::kDown), "%s", fmt(t.price, pd).c_str());
        ImGui::SameLine(w * 0.42f);
        ImGui::TextUnformatted(fmtCompact(t.size).c_str());
        ImGui::SameLine(w * 0.70f);
        ImGui::TextDisabled("%s", fmtTime(t.time, cfg_.chart.localTime, true).substr(11).c_str());
    }
    ImGui::PopFont();
    ImGui::EndChild();
}

void App::drawWatchlistTab() {
    Category cat = md_.category();
    bool locked = autopilot_.enabled();
    if (ImGui::BeginTable("##watch", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("Symbol");
        ImGui::TableSetupColumn("Last");
        ImGui::TableSetupColumn("24h");
        ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 24);
        ImGui::TableHeadersRow();
        std::string remove;
        for (const auto& s : cfg_.watchlist) {
            ImGui::PushID(s.c_str());
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::BeginDisabled(locked);
            if (ImGui::Selectable(s.c_str(), s == md_.symbol(), ImGuiSelectableFlags_AllowOverlap))
                changeSeries(cat, s, md_.tfIndex());
            ImGui::EndDisabled();
            const Ticker* t = md_.tickerFor(cat, s);
            const Instrument* ins = md_.instrument(cat, s);
            ImGui::TableNextColumn();
            if (t) ImGui::TextUnformatted(fmt(t->last, ins ? decimalsOf(ins->tickSizeStr) : 4).c_str());
            else ImGui::TextDisabled("-");
            ImGui::TableNextColumn();
            if (t) ImGui::TextColored(theme::v4(t->change24hPct >= 0 ? theme::kUp : theme::kDown), "%+.2f%%", t->change24hPct);
            ImGui::TableNextColumn();
            if (ImGui::SmallButton("x")) remove = s;
            ImGui::PopID();
        }
        ImGui::EndTable();
        if (!remove.empty())
            cfg_.watchlist.erase(std::remove(cfg_.watchlist.begin(), cfg_.watchlist.end(), remove), cfg_.watchlist.end());
    }
    ImGui::SetNextItemWidth(-90);
    bool add = ImGui::InputTextWithHint("##add", "Add symbol", &newWatch_, ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::SameLine();
    add |= ImGui::Button("Add", ImVec2(-1, 0));
    if (add) {
        std::string s = toUpper(trim(newWatch_));
        if (!s.empty() && std::find(cfg_.watchlist.begin(), cfg_.watchlist.end(), s) == cfg_.watchlist.end())
            cfg_.watchlist.push_back(s);
        newWatch_.clear();
    }
    if (std::find(cfg_.watchlist.begin(), cfg_.watchlist.end(), md_.symbol()) == cfg_.watchlist.end()) {
        if (ImGui::Button(("Add " + md_.symbol()).c_str())) cfg_.watchlist.push_back(md_.symbol());
    }
    ImGui::TextDisabled("Prices refresh every few seconds.");
}

void App::drawPositionsTable() {
    auto positions = broker_->positions();
    if (positions.empty()) {
        ImGui::TextDisabled("No open positions.");
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                            ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable("##pos", 11, flags)) return;
    for (const char* h : {"Symbol", "Side", "Size", "Entry", "Mark", "Liq. (est)", "PnL", "Margin", "Lev", "SL / TP", ""})
        ImGui::TableSetupColumn(h);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (const auto& p : positions) {
        const Instrument* ins = tradeInstrument(p.symbol);
        int pd = ins ? decimalsOf(ins->tickSizeStr) : 4;
        ImGui::PushID(p.symbol.c_str());
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        if (ImGui::Selectable(p.symbol.c_str(), false, ImGuiSelectableFlags_AllowOverlap) && !autopilot_.enabled())
            openTradeChart(p.symbol);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open its chart as the trader that holds it trades it");
        ImGui::TableNextColumn();
        ImGui::TextColored(theme::v4(p.size > 0 ? theme::kUp : theme::kDown), p.size > 0 ? "Long" : "Short");
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(std::fabs(p.size), ins ? decimalsOf(ins->qtyStepStr) : 4).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(p.entry, pd).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(p.mark, pd).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", p.liqPrice > 0 ? fmt(p.liqPrice, pd).c_str() : "-");
        ImGui::TableNextColumn();
        double roe = p.margin > 0 ? p.upnl / p.margin * 100 : 0;
        ImGui::TextColored(theme::v4(p.upnl >= 0 ? theme::kUp : theme::kDown), "%s%s (%+.1f%%)", p.upnl >= 0 ? "+" : "",
                           fmt(p.upnl, 2).c_str(), roe);
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(p.margin, 2).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%sx", fmt(p.leverage, 0).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s / %s", p.stopLoss > 0 ? fmt(p.stopLoss, pd).c_str() : "-",
                    p.takeProfit > 0 ? fmt(p.takeProfit, pd).c_str() : "-");
        ImGui::TableNextColumn();
        if (ImGui::SmallButton("Stops")) {
            stopsSymbol_ = p.symbol;
            stopsSl_ = p.stopLoss;
            stopsTp_ = p.takeProfit;
            stopsOpen_ = true;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("Close")) closePosition(p.symbol);
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void App::drawOrdersTable() {
    auto orders = broker_->openOrders();
    if (orders.empty()) {
        ImGui::TextDisabled("No open orders.");
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                            ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable("##ord", 9, flags)) return;
    for (const char* h : {"Time", "Symbol", "Side", "Type", "Price", "Qty", "Filled", "Status", ""})
        ImGui::TableSetupColumn(h);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (const auto& o : orders) {
        const Instrument* ins = tradeInstrument(o.symbol);
        int pd = ins ? decimalsOf(ins->tickSizeStr) : 4;
        ImGui::PushID(o.id.c_str());
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", fmtTime(o.created, cfg_.chart.localTime).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", o.symbol.c_str());
        ImGui::TableNextColumn();
        ImGui::TextColored(theme::v4(o.side == Side::Buy ? theme::kUp : theme::kDown), "%s", sideApi(o.side));
        ImGui::TableNextColumn();
        ImGui::Text("%s%s", o.type == OrderType::Market ? "Market" : "Limit", o.reduceOnly ? " (reduce)" : "");
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(o.price, pd).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(o.qty, 6).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(o.filled, 6).c_str());
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", o.status.c_str());
        ImGui::TableNextColumn();
        if (ImGui::SmallButton("Cancel")) cancelOrder(o.symbol, o.id);
        ImGui::PopID();
    }
    ImGui::EndTable();
}

void App::drawFillsTable() {
    auto fills = broker_->fills();
    if (fills.empty()) {
        ImGui::TextDisabled("No trades yet.");
        return;
    }
    ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingStretchProp |
                            ImGuiTableFlags_BordersInnerV;
    if (!ImGui::BeginTable("##fills", 8, flags)) return;
    for (const char* h : {"Time", "Symbol", "Side", "Price", "Qty", "Fee", "Realized PnL", "Note"}) ImGui::TableSetupColumn(h);
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableHeadersRow();
    for (const auto& f : fills) {
        const Instrument* ins = tradeInstrument(f.symbol);
        int pd = ins ? decimalsOf(ins->tickSizeStr) : 4;
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", fmtTime(f.time, cfg_.chart.localTime, true).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", f.symbol.c_str());
        ImGui::TableNextColumn();
        ImGui::TextColored(theme::v4(f.side == Side::Buy ? theme::kUp : theme::kDown), "%s", sideApi(f.side));
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(f.price, pd).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(f.qty, 6).c_str());
        ImGui::TableNextColumn();
        ImGui::Text("%s", fmt(f.fee, 4).c_str());
        ImGui::TableNextColumn();
        if (f.realizedPnl != 0)
            ImGui::TextColored(theme::v4(f.realizedPnl >= 0 ? theme::kUp : theme::kDown), "%s%s",
                               f.realizedPnl >= 0 ? "+" : "", fmt(f.realizedPnl, 2).c_str());
        else ImGui::TextDisabled("-");
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", f.note.c_str());
    }
    ImGui::EndTable();
}

void App::drawLogTab() {
    auto entries = Log::get().snapshot();
    ImGui::BeginChild("##log", ImVec2(0, 0));
    ImGui::PushFont(fonts_.mono, 0.0f);
    for (const auto& e : entries) {
        ImU32 col = theme::kText;
        switch (e.level) {
            case LogLevel::Warn: col = theme::kWarn; break;
            case LogLevel::Error: col = theme::kDown; break;
            case LogLevel::Trade: col = theme::kUp; break;
            case LogLevel::AI: col = theme::kAccent; break;
            default: break;
        }
        ImGui::TextDisabled("%s", fmtTime(e.time, true, true).substr(11).c_str());
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::v4(col));
        ImGui::TextWrapped("%s", e.text.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PopFont();
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 20) ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
}

}  // namespace cw
