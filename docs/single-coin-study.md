# One coin at a time: tuning strategies for each coin on its own

The idea tested here is that strategies fail because the same one is run on every coin, and
that tuning a strategy for one coin alone would work. Each coin was treated separately: its
strategies and settings were chosen on its own 2020-23 history, then read once on 2024-26.

Short answer: **tuning for one coin did not work, and it did worse than one rule for all coins.**

- **On 2020-23, every coin's best looked excellent:** a median of +66% a year and a Sharpe of
  1.1. That is what 1,258 tries on one coin's history give by luck. The deflated Sharpe ratio,
  which allows for the number of tries, passed on none of the 63 coins.
- **On 2024-26 those picks made money on 41% of coins**, with a median of −5% a year. All 63
  together, in equal shares, made +2% a year.
- **One rule for every coin did better than each coin's own pick.** The single variant best
  across all coins on 2020-23 made money on 59% of coins in 2024-26. Each coin's own pick beat
  it on only 30% of coins. The app's own strategy library gives the same answer: each coin's
  best made money on 44% of 212 coins and lost −0.040R a trade overall.
- **Bitcoin alone:**
  - The best of 1,135 variants on 2020-23 made +78% a year there.
  - On 2024-26 it made **+5% a year**, the same as holding the BTC perpetual and less than the
    spot price's +12%.
  - Even with hindsight, the best BTC variant on 2024-26 made +29% a year.
- **Choosing the coin does not help either.** The 10 coins whose tuning looked best on 2020-23
  did worse on 2024-26 (median −13% a year) than the other 53 (−2%).
- **Some coins did very well**, for example XRP +51% a year and FTM +136% a year with their
  2020-23 picks. But nothing on 2020-23 told them apart from SOL (−28%) or AVAX (−20%), whose
  picks had looked as good or better.
- **The Echo trader is still the strongest thing measured in this project:** +124% a year on
  held-out 2025-26, with a −54% worst drawdown ([echobot-2-study.md](echobot-2-study.md)).

## What was tested

There were two tests.

### 1. The app's strategy library, each coin on its own

- **The run:** the 123 library strategies × daily, 4h and 1h bars, run with the app's own
  backtest (from [tuning-study.md](tuning-study.md)).
- **Choosing:** for every coin, the strategy and bar length with the best t on that coin's
  2020-23 trades, with at least 20 trades.
- **Reading:** once, on 2024-01..2026-11.

### 2. A deeper sweep with settings tuned per coin

1,258 variants per coin, run as equity curves:

| family | settings |
|---|---|
| close over an EMA or SMA | 10-200 bars |
| EMA crosses | 5-50 / 20-200 |
| Donchian channels | entry 10-100, exit ¼, ½ or all of it |
| Supertrend | ATR 10-21, × 1.5-4 |
| momentum | 5-180 bars |
| MACD | 5 settings, against its signal line or 0 |
| RSI reversion | RSI 2-14, entry at 10/90, 20/80 or 30/70, out at 50 or at the other side |
| Bollinger | 20-100 bars × 1.5-2.5, faded or broken out |
| Keltner breakouts | 20 or 50 bars × 1-3 ATR |
| calendar | day of the week (daily bars); hours of the day (1h bars) |
| buy and hold | |

- **Sides and bars:** each variant was run long only, short only, and long and short, on 1h, 4h
  and daily bars.
- **Fills:** a signal is read at a bar's close and traded at that close.
- **Coins:** every Binance USDT-M perpetual listed by 2021-01-01 that traded 20M+ USDT a day in
  December 2023, which was known before the test years: 63 coins. The 14 delisted during
  2024-26 are kept to their last day, so the test does not favour survivors.
- **Costs and size:** 0.055% fee and 0.02% slippage on each side; funding paid or received;
  1× the account, no leverage. Leverage scales gains and drawdowns alike, and it cannot turn
  a losing rule into a winning one.
- **Choosing:** each coin's variant with the best Sharpe on 2020-23, after a 210-day warm-up and
  with at least 10 entries.
- **Reading:** once, on 2024-01..2026-11.
- **Walk-forward:** every January from 2022 to 2026, each coin re-picks its best variant of
  the 2 years before, or of all the years before, and trades it for that year.
- **Checks:**
  - a plain-Python version of one variant (BTC, daily close over SMA 50, long only) gave the
    same Sharpe and return to 6 digits;
  - buy-and-hold matched the price change less funding, to within 0.1% a year.

**A note on the test years:** 2024-26 was hard for these coins. Holding the median one lost
47% a year (−50% on spot). So beating buy-and-hold is easy here, mostly by being out of the
market. The bar used below is whether a pick made money.

## Results

### Each coin's own pick (the deeper sweep)

| | 2020-23 (where it was chosen) | 2024-26 (read once) |
|---|---|---|
| median Sharpe of the pick | +1.12 | **−0.12** |
| median return a year | +66% | **−5%** |
| picks that made money | all | **41%** of coins |
| all 63 picks together, equal shares | | +2% a year, Sharpe +0.17, worst drawdown −20% |
| holding all 63 together | | −32% a year, worst drawdown −81% |

- **Deflated Sharpe ratio of the picks:** median 0.03. It passed 0.95 on 0% of coins.
- **Did the picks have any skill?** They beat the coin's median variant on 70% of coins.
  Within a coin, a variant's Sharpe on 2020-23 and 2024-26 ranked alike (rank correlation
  +0.32). That comes from families more than from tuning: 1h rules lose to costs in both
  periods, and rules that are seldom in the market lose little in a falling one.
- **What was picked:** mostly RSI reversion, long only (16 of 63 coins on 1h and 4h bars),
  then hours of the day, breakouts and trend rules.

### One rule for all coins, against each coin's own pick

| | 2024-26: coins that made money | median return a year | beat by the coin's own pick on |
|---|---|---|---|
| sweep: 1h RSI 14 under 20, out at 50, long only (best median Sharpe on 2020-23) | 59% | +3% | 30% of coins |
| app library: Forecast strong calls, daily (best t on 2020-23) | 53% | +0.010R a trade | 47% of coins |
| app library: each coin's own best | 44% | −0.014R a trade | |

In the app library test, the 12 coins whose best had t > 3 on 2020-23 did no better: 42% made
money, and together they made −0.012R a trade.

### Walk-forward, re-picking every January

| each coin re-picks from | 2024-26: coins that made money | median a year (holding) | all coins together |
|---|---|---|---|
| the 2 years before | 29% | −19% (−47%) | −6% a year, worst drawdown −31% |
| all the years before | 43% | −6% (−47%) | +4% a year, Sharpe +0.36, worst drawdown −17% |

From 2022 to 2026 the results were similar: −5% and +1% a year for all coins together. The more
often a coin re-tunes on recent data, the worse it does.

### The big coins

The pick was made on 2020-23 and read once on 2024-26. Returns are a year; the drawdown is the
pick's worst on 2024-26.

| coin | pick on 2020-23 | 2020-23 | 2024-26 | worst drawdown | holding 2024-26 (spot) |
|---|---|---|---|---|---|
| BTC | 4h momentum 180, long only | +78% | **+5%** | −39% | +5% (+12%) |
| ETH | 1h Keltner 20 × 3 breakout, long only | +34% | **+19%** | −27% | −16% (−10%) |
| SOL | daily Supertrend 21 × 2.5, long only | +237% | **−28%** | −83% | −15% (−11%) |
| BNB | daily MACD 8/21/5, long only | +186% | **+2%** | −40% | +23% (+22%) |
| XRP | 4h Bollinger 100 × 2 breakout, long only | +72% | **+51%** | −31% | +9% (+16%) |
| DOGE | 4h Donchian 20/10, long only | +88% | **−13%** | −78% | −19% (−13%) |
| ADA | daily EMA 10/50 cross, long only | +135% | **−3%** | −65% | −42% (−38%) |
| LINK | 1h RSI 14 under 20, long only | +36% | **+1%** | −32% | −22% (−15%) |
| AVAX | daily momentum 10, long only | +260% | **−20%** | −73% | −48% (−45%) |
| LTC | daily RSI 5 reversion, both sides | +25% | **+3%** | −17% | −22% (−16%) |
| TRX | 4h RSI 5 under 10, long only | +57% | **+11%** | −6% | +44% (+41%) |
| DOT | 4h RSI 3 reversion, both sides | +84% | **−32%** | −77% | −59% (−58%) |

None of these picks passed the deflated Sharpe test on 2020-23; the highest score was 0.25
(LINK).

### Bitcoin alone, every variant

| | 2024-26 |
|---|---|
| variants that made money | 25% of 1,135 |
| beat holding the perpetual (+5% a year) / the spot price (+12%) | 17% / 8% |
| the best 10 on 2020-23 | median +5% a year (Sharpe +0.17) |
| the best 50 on 2020-23 | median +9% a year (Sharpe +0.33) |
| the worst 50 on 2020-23 | median −68% a year |
| the best variant, in hindsight | 4h EMA 10/100 cross, long only: +29% a year, Sharpe +0.81, worst drawdown −29% |

Holding a BTC perpetual long cost about 15% a year in funding in 2020-23 and 7% a year in
2024-26.

### Choosing the coin

- **The strongest-looking picks did worse:**
  - Across coins, the pick's Sharpe on 2020-23 said nothing about its Sharpe on 2024-26 (rank
    correlation −0.02).
  - Its deflated Sharpe ranked them the wrong way round (−0.25).
  - The 10 coins with the strongest picks made a median −13% a year on 2024-26; the other 53
    made −2%.
- **The biggest 2024-26 winners could not have been found in advance:**
  - Daily MACD on WAVES (+2,001% a year) ranked 311th of 1,105 on 2020-23. That figure is about
    5 months of trading, scaled to a year, before WAVES was delisted in mid-2024.
  - Wednesdays-only on OCEAN ranked 181st of 1,144.
  - Only 157 of 71,607 coin-variant pairs (0.2%) reached a Sharpe above 1.5 on 2024-26. Chance
    alone easily gives that many.

## What it means

- **Tuning on one coin fits its past, not its future.** One coin gives about 3 years of
  history, a handful of big trends and crashes. Among 1,258 variants, some always fit that
  history well (+66% a year here). The next years have different trends and crashes, and the
  fitted settings did no better than an untuned rule.
- **Pooling coins is not why strategies failed.** It is what makes a result believable. A rule
  that works on many coins at once has been tested many times over. A rule that works on one
  coin has been tested once.
- **Nothing here is worth adding to the app.** No pick made money reliably out of sample, so
  none was built in. The scripts below reproduce every number.

## Reproduce

See [tools/single-coin-study/README.md](../tools/single-coin-study/README.md).
