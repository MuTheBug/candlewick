# Turtles and Elliott waves: do they pay? (Turtles no; Elliott waves not reliably)

**Short answer: every Turtle variant and four Elliott wave setups are in the app (0.19.0),
drawn on the chart and tradeable as 11 built-in strategies. None makes money you can count on.**

Test set: 661 Binance perpetuals, 2024-2026, after costs. Each rule was chosen on 2020-2023
only, then judged once on 2024-2026.

- **Turtles:** the rules lost a little on every bar length, about what entries at random later
  bars lost:
  - System 1: −0.05R a trade;
  - System 1 filtered: −0.03R;
  - System 2: −0.17R;
  - Turtle Soup: −0.06R;
  - Soup Plus One: +0.04R.
  - Adding units the Turtle way made every version worse.
- **Elliott waves:**
  - Wave 3: +0.06R a trade;
  - Wave 5: +0.19R (172 trades);
  - Five waves done: +0.18R (322 trades);
  - ABC done: −0.12R;
  - any setup: +0.07R.
  - None is reliably above zero; the best monthly t is 1.5. Daily counts were the one place
    with a hint of more than chance: averaged over all their settings, Wave 3, Wave 5 and any
    setup beat random timing in both periods, but only at t ≈ 1-1.7.
- In 2024-2026, longs lost and shorts made all the profit in both families, as most altcoins
  fell.

## What was built

### Turtle channels (`src/indicators/turtle.cpp`, the `turtle` indicator)

Everything is read on closed bars. A channel at a bar is the highest high and lowest low of the
bars *before* it, never the bar itself.

| rule | in | out |
|---|---|---|
| System 1 | a close above the 20-bar high (below the 20-bar low: short) | a close below the 10-bar low (above the 10-bar high) |
| System 1 filtered | System 1, skipped when the last breakout would have won; after a skip, the 55-bar breakout | as System 1 |
| System 2 | a close above the 55-bar high | a close below the 20-bar low |
| Turtle Soup (Raschke) | a new 20-bar low whose previous 20-bar low is 4+ bars old, closing back above that low (mirror: short) | stop, target or 20 bars |
| Soup Plus One | the bar before made a new low (previous low 3+ bars old) and closed at or below the old low; this bar closes back above it | stop, target or 20 bars |

- **Filter:**
  - Each breakout is followed on paper from its close, stopped at 2 N, out at the exit
    channel.
  - "Would have won" means that paper trade made money, whether or not it was taken.
  - The `turtle_filter_skips_after_a_winner` test walks through it.
- **N:** Wilder's ATR of 20 bars.
  - Stops are 2 N from the fill, as the Turtles used.
  - The Turtles had no profit target.
- **Units (backtest only):**
  - `"pyramid": {"units": 4, "step": 0.5, "period": 20}` adds a unit (the first one's size)
    each time a close is half an N past the last fill.
  - Each add fills at the next open.
  - The whole position's stop rises to 2 N under the newest unit.
  - R stays in units of the first unit's risk.
  - The Auto Trader does not search or pin strategies that add units: it would trade one unit,
    and that would not match the backtest.
- **Drawn:**
  - the entry channel, green on top and red below;
  - the exit channel as thin lines.

### Elliott waves (`src/indicators/elliott.cpp`, the `elliott` indicator)

Swings come from the same zig-zag the other studies use (Swing bars each side, known Swing bars
after the swing). A count only uses swings known at its bar.

An impulse up is six swings, starting with a low: 0, 1, 2, 3, 4, 5. It keeps Elliott's three rules:

- **Wave 2:** never retraces all of wave 1, so 2 stays above 0;
- **Wave 3:** never the shortest of waves 1, 3 and 5;
- **Wave 4:** never enters wave 1's territory, so 4 stays above 1.

The count's proportions:

- wave 1 is at least 2 × ATR(14);
- wave 2 retraces 38.2-78.6% of wave 1;
- wave 3 makes a new high;
- wave 4 retraces at most 61.8% of wave 3.

| setup | in (long; the mirror short) | stop ("wave stop") | target ("wave target") |
|---|---|---|---|
| Wave 3 | after 0-1-2, the first close above 1 | 2 | 2 + 1.618 × wave 1 |
| Wave 5 | after 0-1-2-3-4 with wave 3 longer than wave 1, the close that confirms 4 | 4 | 4 + wave 1 |
| Five waves done | after a whole impulse up, the first close below 4: sell | 5 | 61.8% of the impulse back from 5 |
| ABC done | after an impulse and A, B (below 5), C (above 0, 0.618-1.618 × A), the first close above B | C | 5 |

- A setup still waiting for its close ends unused in three cases:
  - a close goes past its stop;
  - it has waited as long as it took to form;
  - one of its swings is replaced by a more extreme one.
- Each count trades each setup once.
- The chart draws each count's swings and numbers them 1-5 and A-B-C (above highs, below lows):
  - green for impulses up, red for impulses down;
  - named at the end with what it is now ("Wave 3 (long)", "5 waves up", ...).
- The `elliott_counts_and_trades_an_impulse` and `elliott_keeps_the_rules` tests check this on a
  drawn impulse and its mirror.

### Engine additions

- **`"line"` stop and target:** at the price an indicator line gives on the signal bar. The
  stop sits beyond it by `value`%. No trade when the line is on the wrong side of the fill.
  This is how a strategy uses each count's own wave stop and target. The Auto Trader uses the
  same levels live, because they go through `tradeLevels`.
- **`"pyramid"`:** as above, backtest only.

## How it was judged

The method is the same as [the chart pattern study](patterns-study.md):

- **Backtest:** the app's own engine (`bt::run`):
  - in at the next open after the signal close;
  - 0.055% fee a side and 0.02% slippage, plus extra slippage on stops;
  - one position per market;
  - results in R: profit after costs divided by the risk at the stop. Funding is not charged.
- **Data:**
  - 678 Binance USDT-M perpetuals, delisted ones included;
  - 1h bars from 2020 to November 2026, also built into 4h and daily bars;
  - a trade counts only while its market traded 20M+ USDT a day; 661 markets did at some point.
- **Rules tried:**
  - **Turtles:** 24 breakout rules:
    - System 1, filtered and System 2;
    - 1 or 4 units;
    - with or without the EMA 200 trend (longs above it, shorts below);
    - stop 2 N or N / 2.
  - **Soups:** 24 rules:
    - Soup and Soup Plus One;
    - trend or not;
    - stop 1 × ATR or just under the 2-bar low;
    - target 1R, 2R or 3R;
    - out after 20 bars.
  - **Elliott:** 180 rules:
    - Swing 3, 5 or 8;
    - each setup, and any of them;
    - trend or not;
    - wave stop or 1.5 × ATR;
    - wave target, 1.5R or 2.5R.
  - Each rule ran on 1h, 4h and daily bars.
- **Control:**
  - every signal is moved to a random *later* bar within 30 days, on the same side, with its
    stop and target at the same distance;
  - what the signal earns beyond that is what its timing adds.
  - A first version also let the control land *before* the signal. That leaks the future: a
    random long placed before a breakout "knows" the price is about to rise. That control won
    +0.57R a trade on daily bars, so it was replaced.
- **Choose, then test once:**
  - For each family, the rule with the best t-statistic of monthly totals in 2020-2023 was
    picked, over all three bar lengths, from rules with at least 100 trades.
  - That rule was then judged once on 2024-2026.
  - R is capped to [−3, +10] against data glitches.
  - The app's library strategies were re-run through the same harness: they give the same
    trades and the same R.

## Chosen on 2020-2023, tested on 2024-2026

| family | bars | rule | 2020-23 R a trade (t) | 2024-26 trades | 2024-26 R a trade (t) | random later bars | longs | shorts |
|---|---|---|---|---|---|---|---|---|
| System 1 | daily | no trend filter, stop 2 N | +0.10 (0.8) | 4510 | −0.05 (−0.7) | −0.08 | −0.25 | +0.09 |
| System 1 filtered | daily | no trend filter, stop 2 N | +0.12 (1.1) | 3719 | −0.03 (−0.3) | −0.08 | −0.21 | +0.10 |
| System 2 | daily | no trend filter, stop 2 N | +0.17 (1.1) | 2224 | −0.17 (−1.7) | −0.17 | −0.53 | +0.22 |
| System 1 filtered, 4 units | daily | EMA 200 trend, stop 2 N | −0.06 (−0.2) | 2214 | −0.09 (−0.5) | −0.21 | −0.50 | +0.13 |
| Turtle Soup | 4h | EMA 200 trend, stop 1 × ATR, 3R | −0.00 (−0.1) | 10473 | −0.06 (−1.5) | −0.04 | −0.14 | −0.01 |
| Soup Plus One | 4h | EMA 200 trend, stop under the 2-bar low, 2R | +0.00 (0.0) | 3486 | +0.04 (0.9) | −0.18 | −0.14 | +0.17 |
| Wave 3 | 4h | Swing 8, EMA 200 trend, wave stop, 1.5R | +0.10 (1.6) | 3572 | +0.06 (0.8) | −0.01 | −0.12 | +0.19 |
| Wave 5 | daily | Swing 8, EMA 200 trend, 1.5 × ATR, 1.5R | +0.45 (1.6) | 172 | +0.19 (1.4) | +0.08 | −0.15 | +0.30 |
| Five waves done | 4h | Swing 3, EMA 200 trend, wave stop, 1.5R | +0.12 (1.0) | 322 | +0.18 (1.5) | +0.04 | +0.03 | +0.31 |
| ABC done | 1h | Swing 8, EMA 200 trend, wave stop, wave target | +0.05 (1.2) | 310 | −0.12 (−1.9) | −0.04 | −0.09 | −0.14 |
| Any setup | daily | Swing 8, no trend filter, wave stop, 2.5R | +0.23 (1.6) | 485 | +0.07 (0.5) | +0.10 | −0.33 | +0.37 |

- **No rule passes:**
  - None of the 11 is reliably above zero in 2024-2026. The best t is 1.5; about 2 or more
    would be needed.
  - The Elliott rules that made money did so on a few hundred trades, all from shorts.
- **Adding units:**
  - On 4h and 1h bars every 4-unit version lost 0.24-0.62R a trade in both periods; on daily
    bars 0.06-0.51R.
  - Most breakouts fail (a third win). Four units multiply both the losses and the costs on
    the failures, and the rare long trends do not pay for them.

## Every setting averaged

R a trade, 2024-2026 (in brackets: the same trades at random later bars):

| family | 1h | 4h | daily |
|---|---|---|---|
| Turtle System 1 (8 rules) | −0.34 (−0.33) | −0.23 (−0.24) | −0.24 (−0.26) |
| Turtle System 2 (8) | −0.38 (−0.38) | −0.34 (−0.31) | −0.31 (−0.34) |
| Turtle Soup (12) | −0.18 (−0.18) | −0.13 (−0.14) | −0.12 (−0.05) |
| Soup Plus One (12) | −0.09 (−0.17) | +0.01 (−0.12) | −0.03 (−0.11) |
| Wave 3 (36) | −0.02 (−0.04) | +0.01 (−0.04) | +0.09 (+0.01) |
| Wave 5 (36) | −0.05 (−0.04) | −0.16 (−0.02) | +0.18 (+0.06) |
| Five waves done (36) | −0.04 (−0.02) | −0.03 (+0.05) | −0.25 (−0.19) |
| ABC done (36) | −0.06 (−0.00) | +0.04 (−0.02) | −0.01 (−0.35) |
| Any setup (36) | −0.03 (−0.04) | −0.02 (−0.03) | +0.11 (−0.01) |

The Turtle averages include the 4-unit rules, which pull them down.

- **Turtles:**
  - The breakout systems do what random entries do, minus costs.
  - Soup Plus One beat random timing by 0.08-0.13R a trade but still did not make money.
- **Daily Elliott counts:** the most consistent hint in this study.
  - Wave 3, Wave 5 and any setup were positive and above random timing in both 2020-2023
    and 2024-2026.
  - Averaged over all 36 settings, the month-by-month gain over random timing has t = 1.6
    (Wave 3), 1.8 (Wave 5) and 1.4 (any) in 2020-2023, and 1.0, 1.1 and 1.7 in 2024-2026.
  - That is a hint, not evidence. On 1h and 4h bars there was nothing.

## In the app

- **Indicators:**
  - **Turtle channels** (`turtle`): Entry 20, Exit 10, Failsafe 55, N 20. Its hidden lines
    are System 1, System 1 filtered, Turtle Soup, Soup plus one and Last breakout won.
  - **Elliott waves** (`elliott`): Swing 5, Min wave 2 × ATR. Each setup has a signal, stop
    and target line; Signal and Signal stop / target cover any setup.
- **Strategies:** 11 library strategies (123 in all), as in the table above.
  - **Lab:** backtests all of them.
  - **Auto Trader:** searches all but the 4-unit one, and so does pinning a Lab result. The
    wave stop and target work live, because they are read the same way as in the backtest.
- **VPS:** an older server (before 0.19.0) lacks both indicators; the Android indicator sheet
  says so.

## Reproduce

```
make                                   # builds the objects the harness links
g++ -std=c++20 -O2 -Isrc -Ithird_party tools/turtle-elliott-study/classic_backtest.cpp \
    build/obj/src/{core,net,bybit,indicators,backtest,ai,trading,market,news,auto,notify}/*.o \
    build/obj/src/app/config.o -o classic_backtest -lcurl -lssl -lcrypto -lz -lpthread
for tf in 1 4 24; do for m in turtle elliott library; do
  ./classic_backtest <panel dir> $tf $m > $m$tf.tsv; done; done
python3 -I tools/turtle-elliott-study/analyse.py turtle4.tsv elliott24.tsv ...
python3 -I tools/turtle-elliott-study/chosen.py 4:turtle4.tsv 24:turtle24.tsv 1:turtle1.tsv \
    4:elliott4.tsv 24:elliott24.tsv 1:elliott1.tsv
```

The panel is built by `tools/echobot-backtest/panel.py` (1h Binance perpetuals, see its README).
