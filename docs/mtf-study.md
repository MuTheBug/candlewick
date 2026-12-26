# The multi-timeframe study: looking for one indicator with an edge across 1h, 4h and 1D

**Short answer: no such indicator was found, so none was added.** Every indicator and chart reading
in the app was read on 1h, 4h and daily bars of every Binance USDT-M perpetual since 2020. They were
judged one at a time, blended, and handed to a machine-learning model, always on the average plain %
a trade earns after costs and funding, with 2020-2023 used to choose and 2024-2026 used to judge.
Nothing beat the Gainers trader and the Odds trader in a way that holds up once trades are limited
to a few at a time, as a real account is. This note records what was measured so nobody has to
measure it again, and so the numbers in the app can be read in that light.

## What was measured

- **Markets:** 678 USDT-M perpetuals, delisted ones included, 1h bars from 2020-01-01 to 2026-12.
  Used where listed for 30+ days and trading 2M+ USDT a day.
- **When:** after the close of every 4h bar: 3,032,762 market-times.
- **Readings, closed bars only (119):** every standard indicator in the app on each of three
  timeframes. The timeframes are 1h, 4h, and daily bars that end at the decision time (rolling,
  so nothing waits for midnight). The readings:
  - EMA 20/50/100 distances, RSI, MACD and its histogram;
  - Bollinger %b and width, Donchian 20/55, Stochastic, Stochastic RSI;
  - ADX and +DI/-DI, CCI, MFI, Supertrend run, Parabolic SAR side, Ichimoku cloud and Tenkan-Kijun;
  - OBV slope, VWAP distance, Hull slope, Keltner position, ATR %, returns, volume against normal;
  - Heikin-Ashi run and body;
  - the app's own readings: Compass (reading and call), Tide (strength and bar), Proof (state,
    salience, distance from fair) and Odds (both chances).
  - Also: the Gainers radar's chances, funding (last, 3-day, relative), and the market's own
    trend, breadth and BTC readings.

  All were computed by the app's own C++ code. That run found and fixed a crash in the Proof
  indicator on markets that sat almost flat for a while (see the test
  `proof_chart_survives_a_market_that_sat_flat`).
- **Results:** plain % after 0.2% costs a trade. Funding is from the real funding history where
  positions are held longer than a day.

## What came out

1. **The readings rank coins well, and that ranking is worth nothing.** Nearly every trend reading,
   on every timeframe, said the same thing about the next 24 hours: coins that ran ahead of the
   market fall back, and calm, older coins do better than wild new ones. The rank correlation
   reached 0.09, with the same sign in every year. But that is the *median* coin moving. The
   *average* next-day result was flat across the whole range, because the coins that ran ahead
   sometimes run much further. Buying the laggards and selling the leaders lost 0.3-0.5% a trade
   after costs in every year. A stop or a target cannot turn a median edge into money when the
   average is flat.
2. **A machine-learning model on all 183 inputs** (gradient-boosted trees, fitted on 2020-2022,
   tuned on 2023) found almost nothing. It stopped after 16 trees for longs and 1 for shorts, and
   leaned only on the market's mood, not on anything about the coin.
3. **Market timing** (long the market when most coins are above their daily EMA20, or its weekly
   trend is up) looked good across all coins, small ones included: +0.15% a day in 2024-2026.
   On what can be traded (the 20 most liquid coins or BTC, one decision a day, costs on every
   change) it was close to nothing.
4. **Weekly momentum rotation** was the best result, and it is weak. Every day, a new weekly book
   buys the fifth of the 60 most liquid coins with the strongest trend (daily RSI, daily EMA20
   distance, 4h Tide, distance from the 30-day high), sells the weakest fifth, and holds them a
   week, rolled 1/7 a day. Result per position per week, costs and funding included:
   - 2020-2023: +0.8%;
   - 2024-2026: +0.5% to +0.8%, but with a t-statistic of only 1.0-1.5;
   - 2022 lost, 2023-2024 were flat.

   It swung with the start weekday (-0.06% to +1.28% a week) and the number of coins, and it
   needs dozens of positions open.
5. **Classic setups across timeframes** looked strong per trade:
   - buy a 1h or 4h dip inside a 1D uptrend;
   - buy a washout (a 24h crash, a 4h crash on 3x volume);
   - buy the Gainers radar's coins only when their daily trend is down (+0.85% a trade in
     2024-2026 against +0.07% when it is up).

   The averages came from a handful of crash days, when dozens of coins triggered together and
   bounced. Taken in time order with at most 3-5 trades open, every one fell to about zero or
   below (the daily-trend-down Gainers variant: -0.4% a trade in 2024-2026).
6. **Trend following with all timeframes agreeing** traded both sides: LONG when the 1D trend, the
   1W move and the 4h trend are all up, SHORT when all are down, 60 most liquid coins, a wide stop,
   a trailing stop, out within 72 hours. Its side beat a random side on the same entries by about
   0.4% a trade. After costs and funding (shorts in a falling market usually pay funding), with
   4-10 slots shared by both sides, 2024-2026 came out between -0.35% and +0.31% a trade, a
   t-statistic near 0. 2020-2023 was +0.2% to +0.6%.

## What this means for the existing traders

- **Gainers trader:** its +0.18% a trade on 2024-2026 counts every setup, including the crash
  days when dozens came at once. Taken in time order with at most 3 open, it was +0.23% a trade;
  with 5, -0.27%. Both are within noise of zero. Treat it as a bet on rare big moves, sized small.
- **Odds trader:** unchanged (+0.017 of the risk a call in 2024-2026). Its calls are rare and spread
  out, so slot limits matter less.

## How it was run

The readings were dumped by a small C++ program linked against `src/indicators`. The studies are
Python (numpy, and LightGBM for the model). The data comes from data.binance.vision:
- 1h klines of every USDT-M perpetual, the monthly files including delisted contracts;
- the funding-rate files.

The scripts and the downloaded history (several GB) are not part of the repository.
