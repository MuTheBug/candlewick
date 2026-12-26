#include "backtest/library.hpp"

#include "indicators/odds.hpp"

#include <cstdio>
#include <string>

namespace cw::bt {

namespace {

Operand P(const char* field, int shift = 0) {
    Operand o;
    o.kind = Operand::Kind::Price;
    o.field = field;
    o.shift = shift;
    return o;
}

Operand I(const char* id, std::vector<double> params, int line = 0, int shift = 0) {
    Operand o;
    o.kind = Operand::Kind::Indicator;
    o.id = id;
    o.params = std::move(params);
    o.line = line;
    o.shift = shift;
    return o;
}

Operand V(double v) {
    Operand o;
    o.kind = Operand::Kind::Value;
    o.value = v;
    return o;
}

Condition C(Operand l, Op op, Operand r) { return {std::move(l), op, std::move(r)}; }

Group all(std::vector<Condition> c) { return {false, std::move(c)}; }

std::string f(const char* fmt, double a, double b = 0, double c = 0, double d = 0) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), fmt, a, b, c, d);
    return buf;
}

Spec base(std::string name, double atrStop, double targetR) {
    Spec s;
    s.name = std::move(name);
    s.stop = {StopRule::Type::Atr, atrStop, 14};
    s.target = targetR > 0 ? TargetRule{TargetRule::Type::R, targetR, 14} : TargetRule{TargetRule::Type::None, 0, 14};
    s.riskPct = 1.0;
    return s;
}

}  // namespace

std::vector<Spec> libraryStrategies() {
    std::vector<Spec> out;
    const Operand close = P("close");

    // 1. Moving-average crossover.
    for (double fast : {9.0, 20.0})
        for (double slow : {50.0, 100.0, 200.0})
            for (double stop : {1.5, 2.5})
                for (double tr : {2.0, 3.0}) {
                    Spec s = base(f("EMA %g/%g cross (stop %gxATR, %gR)", fast, slow, stop, tr), stop, tr);
                    s.entryLong = all({C(I("ema", {fast}), Op::CrossAbove, I("ema", {slow}))});
                    s.entryShort = all({C(I("ema", {fast}), Op::CrossBelow, I("ema", {slow}))});
                    out.push_back(s);
                }

    // 2. Trend pullback: trade bounces off a fast EMA in the direction of the EMA 200.
    for (double fast : {20.0, 50.0})
        for (double stop : {1.5, 2.0})
            for (double tr : {1.5, 2.5}) {
                Spec s = base(f("Pullback to EMA %g in EMA 200 trend (stop %gxATR, %gR)", fast, stop, tr), stop, tr);
                s.entryLong = all({C(close, Op::Gt, I("ema", {200})), C(P("low"), Op::Lt, I("ema", {fast})),
                                   C(close, Op::Gt, I("ema", {fast})), C(close, Op::Gt, P("open"))});
                s.entryShort = all({C(close, Op::Lt, I("ema", {200})), C(P("high"), Op::Gt, I("ema", {fast})),
                                    C(close, Op::Lt, I("ema", {fast})), C(close, Op::Lt, P("open"))});
                out.push_back(s);
            }

    // 3. Supertrend flips, exit on the opposite flip (optionally with a target).
    for (double len : {10.0, 14.0})
        for (double mult : {2.0, 3.0, 4.0})
            for (double tr : {0.0, 3.0}) {
                Spec s = base(tr > 0 ? f("Supertrend %g,%g flip (%gR)", len, mult, tr) : f("Supertrend %g,%g flip (ride trend)", len, mult),
                              2.0, tr);
                Operand dir = I("supertrend", {len, mult}, 2);
                s.entryLong = all({C(dir, Op::CrossAbove, V(0))});
                s.entryShort = all({C(dir, Op::CrossBelow, V(0))});
                s.exitLong = all({C(dir, Op::Lt, V(0))});
                s.exitShort = all({C(dir, Op::Gt, V(0))});
                out.push_back(s);
            }

    // 4. Donchian channel breakout (turtle style).
    for (double n : {20.0, 55.0})
        for (double stop : {2.0, 3.0})
            for (double tr : {2.0, 3.0}) {
                Spec s = base(f("Donchian %g breakout (stop %gxATR, %gR)", n, stop, tr), stop, tr);
                s.entryLong = all({C(close, Op::Gt, I("dc", {n}, 0, 1))});
                s.entryShort = all({C(close, Op::Lt, I("dc", {n}, 2, 1))});
                out.push_back(s);
            }

    // 5. RSI mean reversion, with and without an EMA 200 trend filter.
    for (double lvl : {25.0, 30.0})
        for (bool filter : {true, false})
            for (double tr : {1.5, 2.0}) {
                Spec s = base("", 2.0, tr);
                if (filter) s.name = f("RSI 14 reversal at %g/%g with EMA 200 filter (stop 2xATR, %gR)", lvl, 100 - lvl, tr);
                else s.name = f("RSI 14 reversal at %g/%g (stop 2xATR, %gR)", lvl, 100 - lvl, tr);
                std::vector<Condition> L = {C(I("rsi", {14}), Op::CrossAbove, V(lvl))};
                std::vector<Condition> S = {C(I("rsi", {14}), Op::CrossBelow, V(100 - lvl))};
                if (filter) {
                    L.push_back(C(close, Op::Gt, I("ema", {200})));
                    S.push_back(C(close, Op::Lt, I("ema", {200})));
                }
                s.entryLong = all(L);
                s.entryShort = all(S);
                out.push_back(s);
            }

    // 6. Bollinger band re-entry (mean reversion).
    for (double k : {2.0, 2.5})
        for (double stop : {1.5, 2.0})
            for (double tr : {1.5, 2.0}) {
                Spec s = base(f("Bollinger 20,%g re-entry (stop %gxATR, %gR)", k, stop, tr), stop, tr);
                s.entryLong = all({C(close, Op::CrossAbove, I("bb", {20, k}, 2))});
                s.entryShort = all({C(close, Op::CrossBelow, I("bb", {20, k}, 0))});
                out.push_back(s);
            }

    // 7. Bollinger breakout confirmed by trend strength (ADX).
    for (double adx : {20.0, 25.0})
        for (double tr : {2.0, 3.0}) {
            Spec s = base(f("Bollinger breakout with ADX > %g (stop 2xATR, %gR)", adx, tr), 2.0, tr);
            s.entryLong = all({C(close, Op::CrossAbove, I("bb", {20, 2}, 0)), C(I("adx", {14}), Op::Gt, V(adx))});
            s.entryShort = all({C(close, Op::CrossBelow, I("bb", {20, 2}, 2)), C(I("adx", {14}), Op::Gt, V(adx))});
            out.push_back(s);
        }

    // 8. MACD signal-line cross with the EMA 200 trend.
    for (double stop : {1.5, 2.5})
        for (double tr : {2.0, 3.0}) {
            Spec s = base(f("MACD cross with EMA 200 trend (stop %gxATR, %gR)", stop, tr), stop, tr);
            s.entryLong = all({C(I("macd", {12, 26, 9}, 1), Op::CrossAbove, I("macd", {12, 26, 9}, 2)),
                               C(close, Op::Gt, I("ema", {200}))});
            s.entryShort = all({C(I("macd", {12, 26, 9}, 1), Op::CrossBelow, I("macd", {12, 26, 9}, 2)),
                                C(close, Op::Lt, I("ema", {200}))});
            out.push_back(s);
        }

    // 9. Failed breakout (sweep and reclaim of the previous N-bar range).
    for (double n : {20.0, 30.0})
        for (double tr : {1.5, 2.0, 3.0}) {
            Spec s = base(f("Failed breakout of %g-bar range (stop past the sweep, %gR)", n, tr), 0, tr);
            s.stop = {StopRule::Type::Swing, 0.1, 1};
            s.entryLong = all({C(P("low"), Op::Lt, I("dc", {n}, 2, 1)), C(close, Op::Gt, I("dc", {n}, 2, 1)),
                               C(close, Op::Gt, P("hl2"))});
            s.entryShort = all({C(P("high"), Op::Gt, I("dc", {n}, 0, 1)), C(close, Op::Lt, I("dc", {n}, 0, 1)),
                                C(close, Op::Lt, P("hl2"))});
            out.push_back(s);
        }

    // 10. Stochastic cross in the direction of the trend.
    for (double tr : {1.5, 2.5}) {
        Spec s = base(f("Stochastic cross in EMA 200 trend (stop 2xATR, %gR)", tr), 2.0, tr);
        s.entryLong = all({C(I("stoch", {14, 3, 3}, 0), Op::CrossAbove, I("stoch", {14, 3, 3}, 1)),
                           C(I("stoch", {14, 3, 3}, 0), Op::Lt, V(30)), C(close, Op::Gt, I("ema", {200}))});
        s.entryShort = all({C(I("stoch", {14, 3, 3}, 0), Op::CrossBelow, I("stoch", {14, 3, 3}, 1)),
                            C(I("stoch", {14, 3, 3}, 0), Op::Gt, V(70)), C(close, Op::Lt, I("ema", {200}))});
        out.push_back(s);
    }
    // 11. Trend following that rides the move with a trailing stop instead of a fixed target.
    for (double n : {20.0, 55.0})
        for (double trail : {2.5, 3.5}) {
            Spec s = base(f("Donchian %g breakout, %gxATR trailing stop", n, trail), 2.0, 0);
            s.trail = {TrailRule::Type::Atr, trail, 14};
            s.entryLong = all({C(close, Op::Gt, I("dc", {n}, 0, 1))});
            s.entryShort = all({C(close, Op::Lt, I("dc", {n}, 2, 1))});
            out.push_back(s);
        }
    for (double fast : {20.0, 50.0})
        for (double trail : {3.0}) {
            double slow = fast == 20 ? 100 : 200;
            Spec s = base(f("EMA %g/%g cross, %gxATR trailing stop", fast, slow, trail), 2.0, 0);
            s.trail = {TrailRule::Type::Atr, trail, 14};
            s.entryLong = all({C(I("ema", {fast}), Op::CrossAbove, I("ema", {slow}))});
            s.entryShort = all({C(I("ema", {fast}), Op::CrossBelow, I("ema", {slow}))});
            out.push_back(s);
        }

    // 12. Break-even protection: move the stop to the entry after 1R.
    for (double fast : {20.0, 50.0}) {
        Spec s = base(f("Pullback to EMA %g in EMA 200 trend, break-even at 1R (3R)", fast), 2.0, 3.0);
        s.trail = {TrailRule::Type::Breakeven, 1.0, 14};
        s.entryLong = all({C(close, Op::Gt, I("ema", {200})), C(P("low"), Op::Lt, I("ema", {fast})),
                           C(close, Op::Gt, I("ema", {fast})), C(close, Op::Gt, P("open"))});
        s.entryShort = all({C(close, Op::Lt, I("ema", {200})), C(P("high"), Op::Gt, I("ema", {fast})),
                            C(close, Op::Lt, I("ema", {fast})), C(close, Op::Lt, P("open"))});
        out.push_back(s);
    }
    for (double n : {20.0, 55.0}) {
        Spec s = base(f("Donchian %g breakout, break-even at 1R (3R)", n), 2.0, 3.0);
        s.trail = {TrailRule::Type::Breakeven, 1.0, 14};
        s.entryLong = all({C(close, Op::Gt, I("dc", {n}, 0, 1))});
        s.entryShort = all({C(close, Op::Lt, I("dc", {n}, 2, 1))});
        out.push_back(s);
    }
    // 15. The Proof chart's strong signals: setups that already had a clear
    // walk-forward record on this market, traded the way they were graded.
    for (double t : {1.5, 2.0, 2.5}) {
        Spec s = base(f("Proof chart strong signals (evidence %g)", t), 1.5, 2.0);
        s.maxBars = 30;
        Operand sig = I("proof", {20, t}, 3);
        s.entryLong = all({C(sig, Op::Gt, V(0.5))});
        s.entryShort = all({C(sig, Op::Lt, V(-0.5))});
        out.push_back(s);
    }
    // 16. Tide turns: the trend lines up at almost every time scale from 4 to
    // 128 bars. Followed; faded (some markets snap back after them); and only
    // the turns whose direction already had a clear walk-forward record.
    {
        Spec s = base("Tide turns, followed (out after 10 bars)", 2.0, 0);
        s.maxBars = 10;
        Operand turn = I("tide", {10, 2.0}, 1);
        s.entryLong = all({C(turn, Op::Gt, V(0.5))});
        s.entryShort = all({C(turn, Op::Lt, V(-0.5))});
        out.push_back(s);
    }
    {
        Spec s = base("Tide turns, faded (out after 10 bars)", 2.0, 0);
        s.maxBars = 10;
        Operand turn = I("tide", {10, 2.0}, 1);
        s.entryLong = all({C(turn, Op::Lt, V(-0.5))});
        s.entryShort = all({C(turn, Op::Gt, V(0.5))});
        out.push_back(s);
    }
    {
        Spec s = base("Tide strong turns (evidence 2, out after 10 bars)", 2.0, 0);
        s.maxBars = 10;
        Operand sig = I("tide", {10, 2.0}, 2);
        s.entryLong = all({C(sig, Op::Gt, V(0.5))});
        s.entryShort = all({C(sig, Op::Lt, V(-0.5))});
        out.push_back(s);
    }
    // 17. Compass calls: LONG while the trend over 4 to 30 days is clearly up, out
    // once it fades; SHORT the mirror way, only where SHORT calls have paid on
    // these bars. A wide stop guards against a crash between two bars.
    {
        Spec s = base("Compass calls (LONG, SHORT or out)", 8.0, 0);
        Operand call = I("compass", {}, 1);
        s.entryLong = all({C(call, Op::Gt, V(0.5))});
        s.exitLong = all({C(call, Op::Lt, V(0.5))});
        s.entryShort = all({C(call, Op::Lt, V(-0.5))});
        s.exitShort = all({C(call, Op::Gt, V(-0.5))});
        out.push_back(s);
    }
    // 18. Odds calls: at the bar the Odds chart makes a call, in on its side with its
    // target (0.6 typical day moves on 1h bars and longer, 0.3 on shorter ones: a target
    // of 0 day moves means the chart's own) and stop (0.75 day moves), out at either.
    // SHORT calls only, unless LONG calls have paid on these bars; none for 48 hours
    // after a call that lost (the chart rests).
    {
        Spec s = base(kOddsStrategy, 2.0, 0);
        s.stop = {StopRule::Type::Move, odds::kStopTight, 14};
        s.target = {TargetRule::Type::Move, 0, 14};
        Operand call = I("odds", {}, 2);
        s.entryLong = all({C(call, Op::Gt, V(0.5))});
        s.entryShort = all({C(call, Op::Lt, V(-0.5))});
        out.push_back(s);
    }
    // 19. Forecast strong calls: at a close where the Forecast chart's 4-bar forecast is
    // strong (the top fiftieth of 2020-2023), in on its side, out 4 bars later; a wide stop
    // guards against a crash. Measured on 2024-2026 it made about nothing after costs, so the
    // Auto Trader does not search it; the Lab and "auto-trade this chart" can still test it.
    {
        Spec s = base(kForecastStrategy, 4.0, 0);
        s.maxBars = 4;
        Operand call = I("forecast", {}, 1);
        s.entryLong = all({C(call, Op::Gt, V(0.5))});
        s.entryShort = all({C(call, Op::Lt, V(-0.5))});
        out.push_back(s);
    }
    // 20. Fibonacci clusters: zones where retracements and extensions of at least 4
    // different swing legs agree. Bounce: a rising bar dips into the support zone and
    // closes back above it (the mirror at resistance), with the EMA 200 trend.
    // Breakout: a rising bar closes above the whole resistance zone (the mirror below
    // support), with the trend. 21. The same on support / resistance from the two
    // higher timeframes (a zone where both agree, or three swings of the nearer one).
    // Chosen on 2020-2023 on 661 Binance perpetuals; on 2024-2026 they earned what the
    // same rules earned on levels moved 1-3% off (docs/levels-study.md): what they
    // make comes from trading with the trend, not from the levels.
    {
        const Operand ema200 = I("ema", {200});
        auto levels = [&](const char* name, const char* id, std::vector<double> params, int line, StopRule stop) {
            Spec s = base(name, 1.5, 2.5);
            s.stop = stop;
            Operand sig = I(id, std::move(params), line);
            s.entryLong = all({C(sig, Op::Gt, V(0.5)), C(close, Op::Gt, ema200)});
            s.entryShort = all({C(sig, Op::Lt, V(-0.5)), C(close, Op::Lt, ema200)});
            out.push_back(s);
        };
        const StopRule atr15{StopRule::Type::Atr, 1.5, 14}, swing{StopRule::Type::Swing, 0.2, 3};
        levels(kFibBounceStrategy, "fibcluster", {4, 0.25, 3}, 4, atr15);
        levels(kFibBreakoutStrategy, "fibcluster", {4, 0.25, 3}, 5, atr15);
        levels(kMtfBounceStrategy, "mtfsr", {3, 0.25, 8}, 4, atr15);
        levels(kMtfBreakoutStrategy, "mtfsr", {3, 0.25, 8}, 5, swing);
    }
    // 22. Chart patterns: a close out of a wedge, triangle, double top or bottom, head and
    // shoulders or flag, the way the pattern points (a symmetrical triangle either way),
    // with the EMA 200 trend. One strategy per family, each with the swing size, volume
    // rule, stop and target that did best on 4h bars in 2020-2023 (docs/patterns-study.md).
    // In 2024-2026, the years kept back for the test, they made on 4h bars: wedges -0.07R a
    // trade, triangles +0.04R, doubles +0.04R, heads and shoulders +0.11R, flags +0.01R, none
    // of it reliably above zero; longs lost and shorts made all of it. On 1h bars they made
    // about nothing. Averaged over every setting, wedges, doubles and heads and shoulders beat
    // the same trades at random nearby bars and plain breakouts; triangles and flags did not.
    {
        const Operand ema200 = I("ema", {200});
        auto pattern = [&](const char* name, std::vector<double> params, int line, StopRule stop, double target) {
            Spec s = base(name, 1.5, target);
            s.stop = stop;
            Operand sig = I("patterns", std::move(params), line);
            s.entryLong = all({C(sig, Op::Gt, V(0.5)), C(close, Op::Gt, ema200)});
            s.entryShort = all({C(sig, Op::Lt, V(-0.5)), C(close, Op::Lt, ema200)});
            out.push_back(s);
        };
        const StopRule atr15{StopRule::Type::Atr, 1.5, 14};
        auto below = [](int swing) { return StopRule{StopRule::Type::Swing, 0.2, 3 * swing}; };
        pattern(kWedgeStrategy, {5, 2, 0.5, 1.5}, 3, below(5), 2.5);
        pattern(kTriangleStrategy, {8, 2, 0.5, 1.5}, 4, atr15, 2.5);
        pattern(kDoubleStrategy, {8, 2, 0.5, 1.5}, 5, atr15, 2.5);
        pattern(kHeadShouldersStrategy, {5, 2, 0.5, 1.5}, 6, below(5), 2.5);
        pattern(kFlagStrategy, {8, 2, 0.5, 1.5}, 7, below(8), 1.5);
    }
    // 23. The Turtles (Dennis and Eckhardt, 1983): System 1 buys a close above the 20-bar
    // high and sells out on a close below the 10-bar low; System 1 filtered skips a breakout
    // after one that would have won, and takes the 55-bar breakout instead when it comes;
    // System 2 is 55 / 20. Stops at 2 N (ATR 20), no target, as the Turtles traded. The
    // 4-unit version adds a unit every N / 2 in profit and raises the whole stop to 2 N under
    // the newest (the backtest only: the Auto Trader does not search or pin it). Turtle Soup
    // (Raschke) fades a new 20-bar low whose last low is 4+ bars old once the bar closes back
    // above that low; Soup Plus One a day later. Each rule's trend filter, stop and target
    // did best in 2020-2023 on 661 Binance perpetuals (System 1, 1-2 daily; Soups 4h). In
    // 2024-2026 they made: System 1 -0.05R a trade, filtered -0.03R, System 2 -0.17R, 4 units
    // -0.09R, Soup -0.06R, Soup Plus One +0.04R, about what entries at random later bars made;
    // longs lost and shorts made all of it (docs/turtle-elliott-study.md).
    {
        const Operand ema200 = I("ema", {200});
        auto turtle = [&](const char* name, std::vector<double> params, int line, bool trend, int units) {
            Spec s = base(name, 2.0, 0);
            s.stop = {StopRule::Type::Atr, 2.0, 20};
            Operand sig = I("turtle", params, line);
            s.entryLong = all({C(sig, Op::Gt, V(0.5))});
            s.entryShort = all({C(sig, Op::Lt, V(-0.5))});
            if (trend) {
                s.entryLong.conditions.push_back(C(close, Op::Gt, ema200));
                s.entryShort.conditions.push_back(C(close, Op::Lt, ema200));
            }
            s.exitLong = all({C(close, Op::Lt, I("turtle", params, 3))});
            s.exitShort = all({C(close, Op::Gt, I("turtle", params, 2))});
            s.pyramid = {units, 0.5, 20};
            out.push_back(s);
        };
        turtle(kTurtleS1Strategy, {20, 10, 55, 20}, 5, false, 1);
        turtle(kTurtleS1FilteredStrategy, {20, 10, 55, 20}, 6, false, 1);
        turtle(kTurtleS2Strategy, {55, 20, 55, 20}, 5, false, 1);
        turtle(kTurtleUnitsStrategy, {20, 10, 55, 20}, 6, true, 4);
        auto soup = [&](const char* name, int line, StopRule stop, double target) {
            Spec s = base(name, 1.0, target);
            s.stop = stop;
            s.maxBars = 20;
            Operand sig = I("turtle", {20, 10, 55, 20}, line);
            s.entryLong = all({C(sig, Op::Gt, V(0.5)), C(close, Op::Gt, ema200)});
            s.entryShort = all({C(sig, Op::Lt, V(-0.5)), C(close, Op::Lt, ema200)});
            out.push_back(s);
        };
        soup(kTurtleSoupStrategy, 7, {StopRule::Type::Atr, 1.0, 14}, 3.0);
        soup(kTurtleSoupPlusOneStrategy, 8, {StopRule::Type::Swing, 0.1, 2}, 2.0);
    }
    // 24. Elliott waves, counted by rule on swing highs and lows (wave 2 above 0, wave 3
    // never the shortest, wave 4 above 1): buy the close above 1 after 0-1-2 (wave 3), buy
    // when 4 is confirmed (wave 5), sell the close below 4 after a whole impulse (five waves
    // done), buy the close above B after an A-B-C correction (ABC done); mirrors short. "Wave
    // stop" is the count's own level (2, 4, 5 or C) less 0.2%; "wave target" the count's.
    // Chosen on 2020-2023 (wave 3 and five waves done 4h, wave 5 and any setup daily, ABC
    // 1h). In 2024-2026 they made: wave 3 +0.06R a trade, wave 5 +0.19R (172 trades), five
    // waves done +0.18R (322), ABC -0.12R, any +0.07R; none reliably above zero (monthly t
    // below 1.5), longs lost and shorts made all of it (docs/turtle-elliott-study.md).
    {
        const Operand ema200 = I("ema", {200});
        // Lines: 0-3 each setup's signal, 4 any; stops and targets 5/6, 7/8, 9/10, 11/12, 13/14.
        auto wave = [&](const char* name, double swing, int line, bool waveStop, double target, bool trend) {
            const std::vector<double> params = {swing, 2};
            Spec s = base(name, 1.5, target);
            if (waveStop) {
                s.stop = {StopRule::Type::Line, 0.2, 14};
                s.stop.level = I("elliott", params, 5 + 2 * line);
            }
            if (target <= 0) {
                s.target = {TargetRule::Type::Line, 0, 14};
                s.target.level = I("elliott", params, 6 + 2 * line);
            }
            Operand sig = I("elliott", params, line);
            s.entryLong = all({C(sig, Op::Gt, V(0.5))});
            s.entryShort = all({C(sig, Op::Lt, V(-0.5))});
            if (trend) {
                s.entryLong.conditions.push_back(C(close, Op::Gt, ema200));
                s.entryShort.conditions.push_back(C(close, Op::Lt, ema200));
            }
            out.push_back(s);
        };
        wave(kElliottWave3Strategy, 8, 0, true, 1.5, true);
        wave(kElliottWave5Strategy, 8, 1, false, 1.5, true);
        wave(kElliottFiveWavesStrategy, 3, 2, true, 1.5, true);
        wave(kElliottAbcStrategy, 8, 3, true, 0, true);
        wave(kElliottAnyStrategy, 8, 4, true, 2.5, false);
    }
    // 25. The twelve-methods study.
    {
        const Operand ema200 = I("ema", {200});
        // signal: the rule's +1 / -1 line; stop: a line of the same indicator (-1: 2.5 ATR); state: its
        // +1 / -1 line that closes the trade when it turns (-1: none); target: a line (> 0) or R.
        auto rule = [&](const char* name, const char* id, std::vector<double> params, int signal, int stop, int state, double r,
                        int target, bool trend) {
            Spec s = base(name, 2.5, r);
            if (stop >= 0) {
                s.stop = {StopRule::Type::Line, 0, 14};
                s.stop.level = I(id, params, stop);
            }
            if (target >= 0) {
                s.target = {TargetRule::Type::Line, 0, 14};
                s.target.level = I(id, params, target);
            }
            const Operand sig = I(id, params, signal);
            s.entryLong = all({C(sig, Op::Gt, V(0.5))});
            s.entryShort = all({C(sig, Op::Lt, V(-0.5))});
            if (trend) {
                s.entryLong.conditions.push_back(C(close, Op::Gt, ema200));
                s.entryShort.conditions.push_back(C(close, Op::Lt, ema200));
            }
            if (state >= 0) {
                s.exitLong = all({C(I(id, params, state), Op::Lt, V(-0.5))});
                s.exitShort = all({C(I(id, params, state), Op::Gt, V(0.5))});
            }
            out.push_back(std::move(s));
            return &out.back();
        };
        {
            const std::vector<double> p = {9, 26, 52, 26};
            Spec* s = rule(kTkCrossStrategy, "ichimoku", p, 5, 6, -1, 0, -1, false);
            s->exitLong = all({C(I("ichimoku", p, 0), Op::Lt, I("ichimoku", p, 1))});
            s->exitShort = all({C(I("ichimoku", p, 0), Op::Gt, I("ichimoku", p, 1))});
        }
        rule(kAcceptanceStrategy, "profile", {0}, 3, 4, -1, 2, -1, true);
        {
            // The turn's own bar, closing beyond the whole cloud (both leading spans) on the turn's side.
            Spec* s = rule(kHiLoStrategy, "hilo", {20}, 1, -1, 1, 0, -1, false);
            const Operand was = I("hilo", {20}, 1, 1);
            s->entryLong.conditions.push_back(C(was, Op::Lt, V(-0.5)));
            s->entryShort.conditions.push_back(C(was, Op::Gt, V(0.5)));
            for (int span : {2, 3}) {
                const Operand edge = I("ichimoku", {9, 26, 52, 26}, span);
                s->entryLong.conditions.push_back(C(close, Op::Gt, edge));
                s->entryShort.conditions.push_back(C(close, Op::Lt, edge));
            }
        }
        rule(kBrickBreakoutStrategy, "bricks", {1.0}, 2, 3, -1, 3, -1, true);
        rule(kHagopianStrategy, "pitchfork", {12, 1}, 3, 4, -1, 0, 5, true);
        rule(kTripleTopStrategy, "pnf", {0.5}, 5, 6, 4, 0, -1, true);
        rule(kChochStrategy, "structure", {10}, 2, 3, 6, 0, -1, true);
        {
            Spec* s = rule(kEffortStrategy, "vsa", {1.5, 10}, 1, 2, -1, 0, -1, false);
            s->exitLong = all({C(I("vsa", {1.5, 10}, 0), Op::Lt, V(0))});
            s->exitShort = all({C(I("vsa", {1.5, 10}, 0), Op::Gt, V(0))});
        }
    }
    return out;
}

bool isTrendRule(const std::string& name) {
    auto starts = [&](const char* p) { return name.rfind(p, 0) == 0; };
    if (starts("EMA ")) return name.find(" cross") != std::string::npos;
    return starts("Supertrend ") || starts("Donchian ") || name == kTurtleS1Strategy || name == kTurtleS1FilteredStrategy ||
           name == kTurtleS2Strategy;
}

std::vector<Spec> trendStrategies() {
    std::vector<Spec> out;
    for (auto& s : libraryStrategies())
        if (isTrendRule(s.name)) out.push_back(std::move(s));
    return out;
}

std::optional<Spec> libraryStrategy(const std::string& name) {
    for (auto& s : libraryStrategies())
        if (s.name == name) return s;
    return std::nullopt;
}

std::string chartSignalOf(const Spec& s) {
    for (const Group* g : {&s.entryLong, &s.entryShort, &s.exitLong, &s.exitShort})
        for (const Condition& c : g->conditions)
            for (const Operand* o : {&c.left, &c.right})
                if (o->kind == Operand::Kind::Indicator && (o->id == "compass" || o->id == "tide" || o->id == "proof" || o->id == "odds" ||
                                                              o->id == "forecast"))
                    return o->id;
    return "";
}

}  // namespace cw::bt
