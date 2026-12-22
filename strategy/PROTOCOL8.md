# Protocol for the eighth search: other years, data never used, ideas never tried (written before any return of it was computed)

2020-07..2026-11 has been searched seven times and proves nothing on its own any more. **Spot prices from 2017-07 to 2020-06 have never been looked at.**
So this search *chooses* on the old years and *tests* on the later ones, each candidate once.

**Old years.** Binance spot, every USDT and BTC pair, delisted ones included, hourly candles. BTC pairs are turned into dollars (not used below 100 satoshi, where one price step is
over 1%). No stablecoins, fiat or leveraged tokens. Coins with $1M a day or more, 30+ days old. The scored period starts with the first month that has 20 such coins and ends
2020-06-30. Costs as always (5.5 bps + 1-50 bps by liquidity, filled one hour later). No funding: perps hardly existed. Shorts are assumed possible though they mostly were
not, so this tests ideas, not money anyone could have made.

## A. What is in the app, on the old years. Nothing is chosen
1. **The 50 settings as they are**, funding weights at zero. Beside it, the same without funding on 2020-07..2026-11, and both halves (ranking, trend) alone.
2. **The short guard** as in the app (2 daily volatilities, shorts only), days ending 00:00, 08:00 and 16:00 UTC. It has failed White's test and was found on the data it was
   judged on; this is its first clean test. **It passes if at all three hours the average month is no lower and the worst fall smaller**, also at 2x costs.

## B. New ideas from candles alone. Sign and setting fixed here (long what is named first)
Each ranks the 60 most traded coins like the book does (outer 60%, 5 days smoothing, beta-neutral).
1. *peers*: the 10 coins that move most like it (60 days, BTC's part removed) rose over the last 5 days, against fell.
2. *gap*: it fell behind those peers over 3 days, against ran ahead.
3. *us hours*: its 20-day return came from 12:00-20:00 UTC, against from the other hours.
4. *jumps*: its hourly moves of the last 7 days were jumps down, against jumps up.
5. *gain*: price above the average price paid in 60 days (weighted by turnover), against below.
6. *unit price*: expensive per coin, against cheap (a lottery ticket).
7. *trade size*: average trade grew (5 days against 60), against shrank.
8. *trade count*: fewer trades than usual (5 days against 60), against more (attention).
9. *down beta*: falls harder with BTC than it rises with it (90 days), against the reverse.
10. *correlation*: moves little with BTC (60 days), against much.
11. *long reversal*: fell between 360 and 60 days ago, against rose.
12. *steady turnover*: turnover changes little from day to day (30 days), against much.
13. *alts against BTC* (a timing sleeve, not a ranking): the 30 most traded alts against BTC in the direction their ratio has gone over 10, 20, 40 and 80 days.
- **An idea passes if its Sharpe in the old years is 0.6 or more before costs and above 0 in each half of them.** All that pass, equally weighted, become one candidate: the
  app's book with a quarter of the risk in them.

## C. The app's own knobs, chosen on the old years
1. **Holding longer**: the mean of the last 1 (now), 3, 5 or 10 daily books.
2. **Ranking against trend**: trend at 0.5, 1 (now) or 2 times its weight.
3. **The 50 settings picked again**: the 2,900 trials of the first search ranked by their score on the old years (no funding) and on 2020-07..2023-12, best 50 by the mean of the
   two ranks. Tested on 2024-01..2026-11, which neither version was tuned on.
- 1 and 2 become candidates only if another value than today's has the higher Sharpe after costs in both halves of the old years.

## D. Data that only exists later. Signs fixed here. Chosen on data to 2024-12, tested on 2025-01..2026-11
1. *book imbalance*: more money resting to buy than to sell within 2% of the price (3 days), against less. From 2023.
2. *deep book*: much money resting within 2% for its turnover, against little.
3. *book filling up*: more resting money than its own 30-day average, against less.
4. *lira share*: small share of spot turnover in Turkish lira (30 days), against large (small savers' favourites).
5. *new on spot*: short coins whose spot market opened in the last 30 days while the perp already existed, against the rest.
6. *steady funding*: funding that changes little (30 days), against much.
7. *dated futures premium* (a timing sleeve on BTC and ETH): long when the yearly premium of dated futures is low for the last 365 days, short when high.
- Same pass rule (0.6 before costs, above 0 in at least two thirds of its years to 2024), same quarter of the risk, one candidate.

## Accept
A candidate replaces the current version only if it is better (Sharpe, and average month at the same worst fall) over its whole test, in 2025-01..2026-11 alone and in at least
five of seven years (C3: all three; D: both), also at 2x costs, and if luck is unlikely: blocks of 20 days drawn at random, p <= 0.05 **divided by the number of candidates**.
White's check over every variant of every search is shown as well. Mixes at an eighth and at half of the risk are shown as neighbours; they are not chosen from.

## Log
- Old panel built (`old_panel.py`): 247 coins. The first month with 20 of them above $1M a day is December 2017, so **the old years are 2017-12-01..2020-06-30, halves split at
  2019-04-01**. Fixed on coin counts, before any return.
- **A1, the app's strategy on the old years, unchanged, funding off: it holds.** This is its first test on data nobody had looked at.

| 2017-12..2020-06, average month / worst month / worst fall / Sharpe | At usual costs | At 2x costs |
|---|---|---|
| Days end 00:00 (the app) | **+5.8% / -9% / -25% / 1.80** | +4.7% / -10% / -29% / 1.51 |
| 08:00 | +4.6% / -11% / -24% / 1.61 | +3.4% / -12% / -28% / 1.24 |
| 16:00 | +5.8% / -14% / -22% / 1.78 | +4.7% / -15% / -24% / 1.48 |
| Ranking alone / trend alone, 00:00 | +4.8%, 1.53 / +1.6%, 0.65 | +3.5%, 1.20 / +0.9%, 0.46 |

- **A2, the short guard on the old years: failed.** 00:00: +5.8% a month with and without it, fall -24% against -25%. 08:00: +3.9% against +4.6%, fall -31% against -24%. 16:00: no
  difference. At 2x costs worse at all three hours. Closing random shorts at the same hours did as well or better. There were no perps to squeeze then, so it may still help
  against squeezes. But its smaller falls are seen in 2025-26 only: in 2020-07..2024-12, years it was picked on, it made 8.2% a month against 7.7% and fell just as deep (-25%). **It stays off by default.**
- **B, chosen on the old years** (Sharpe before costs; halves): passed *peers* 0.91 (1.15, 0.75), *us hours* 1.44 (1.38, 1.50), *gain* 0.82 (0.52, 1.07), *steady turnover* 1.16 (0.36,
  1.81), *alts against BTC* 1.31 (2.02, 0.76). Failed: gap -1.05, jumps -0.74, unit price -0.13, trade size -0.34, trade count 0.37 (below 0.6), down beta 0.00, correlation -0.83,
  long reversal -0.34. The five that passed are the candidate, equally weighted, at a quarter of the risk. Their results on 2020-2026 have not been looked at.
- **C1, C2**: holding 1, 3, 5, 10 days: Sharpe 1.80, 1.71, 1.56, 1.29. Trend at 0.5, 1, 2: 1.79, 1.80, 1.59, and no value beats today's in both halves. **Both stay; no candidate.**
- **C3**: of 2,900 trials, scores in the old years and in 2020-2023 agree (rank correlation 0.39). The app's 50 have a median Sharpe of 1.42 there against 0.99 for all trials, and 82% of them
  are above the median, so picking them was not only luck. Picked again with both periods (`configs_repick.json`): 15 of the 50 are the same. Frozen here before its test.
- **Test of B (2020-07..2026-11, once): failed.** Book 5.0% a month in 2025-26, with the five ideas 4.7% and a deeper fall (-30% against -26%); better in 3 of 7 years; Sharpe -0.15 at equal
  volatility. Alone the five fell from about 1 in the old years to 0.5; *us hours* and *alts against BTC* turned negative.
- **Test of C3 (2024-01..2026-11, once): failed.** Picked again: 5.4% a month, fall -30%. The app's 50: 5.8%, -26%.
- **D with the signs fixed above, to 2024: none passes** (Sharpe before costs): book imbalance **-2.11** (2023 -2.8, 2024 -1.5), deep book 0.74 (-0.2, 1.6), book filling up 0.28, lira
  share 0.29, steady funding 0.06, new on spot -0.80 (0.3 coins at a time), dated futures premium **-0.75** (all four years below 0).

### Added after seeing D up to 2024, before anything of it after 2024 was looked at
Two signs were wrong in every year. Turned around they are new hypotheses made on data to 2024, so that data is no evidence for them; **2025-01..2026-11 is unseen for both** and is
their one test, as the third candidate (so p <= 0.05 / 3):
- *resting sellers*: more money resting to sell than to buy within 2% of the price (3 days), against more to buy. *futures premium followed*: long BTC and ETH when the premium of dated futures
  is high for its last 365 days, short when low. Settings stay as fixed above. Equal weights, a quarter of the risk.
- First, on data to 2024 only, *resting sellers* must also hold at 1, 3 and 5% from the price, over 1, 5 and 10 days, and after taking out what the last 1, 3 and 7 days' returns explain.
  If not, it is dropped untested.
- Correction: depth was downloaded for the 40 most traded coins and for the two days before a coin enters them, so a coin ranked 41-60 had depth only if it was about to rise. From here on
  depth signals rank the 40 most traded only.
- **Resting sellers, data to 2024 (23 months), after costs**: Sharpe 1.2-1.9 at 1, 2, 3, 4 and 5% from the price; 1.4-1.8 over 1, 3, 5, 10 and 20 days; 1.3 with recent returns and volatility taken
  out (they explain little: rank correlation 0.09-0.17). As fixed (2%, 3 days): 1.53, half-years +0.6 +1.8 +1.8 +1.6, correlation with the book 0.21. The effect lasts for over a week. It goes to its test.
- Still before looking: the two turned-around ideas have nothing to do with each other, so they are **two candidates, not one**: the book with a quarter of the risk in *resting sellers* (2%, 3 days), and
  the book with a quarter of the risk in *futures premium followed*. With B and C3 that makes four candidates: **p <= 0.0125 each**. Test: `rounds/t8.py`, once, 2025-01..2026-11.
- **A1 on 2020-07..2026-11 without funding signals**: 5.3% a month, Sharpe 1.89 (2025-26: 4.0%, 1.53; with funding 5.0%, 1.80). With the old years: 2018 1.2, 2019 1.7, 2020 2.4 / 4.5, 2021 3.0, 2022 0.5, 2023
  1.3, 2024 2.1, 2025 2.6, 2026 0.5. **The part made of candles alone earned in every year since 2018, with about the same Sharpe before and after 2020.**
- **Test of the two turned-around ideas (2025-01..2026-11, once): both failed.** *Resting sellers* at a quarter of the risk: 6.0% a month against 5.0%, same worst fall (5.0% against 4.3% at 2x costs), Sharpe
  +0.31 at equal volatility, but p 0.16 (0.0125 needed), and all of the gain is 2025: alone its half-years were +2.4, +1.1, -0.7, -1.8. *Futures premium followed*: 4.6% a month, worse.

## Second batch of unused data (rules written before any return of it was computed)
Coin Metrics' public daily files (to 2026-05-24): **circulating supply** (their market cap estimate divided by the price, 763 coins; the big unlocks of ARB, SUI, TIA and ENA are in it on their dates), active
addresses, realised value (MVRV), exchange flows. Also Binance spot taker buying, the index price of other exchanges, coin-margined funding, stablecoin prices. On-chain data and supply are used one day late.
1. *dilution* (long coins whose supply grew least in 90 days, short those it grew most; at least 30 days of data). The idea with the best reason behind it: stocks that issue shares do badly.
2. *turnover for its size*: small perp turnover (30 days) for the market cap, against large.  3. *size*: large market cap against small.
4. *users growing*: active addresses, 14 days against 90.  5. *cheap per user*: market cap per active address (30 days) low for its own last year, against high.  6. *MVRV*: high against low.
7. *spot buyers*: share of spot turnover that is taker buying (5 days), high against low.  8. *other exchanges pay more*: index price above Binance spot (3 days, against its own 30-day mean), against below.
9. *coin-margined funding* above USDT-margined funding (7 days), against below.
10. Timing of BTC and ETH: *dollar premium* (USDT dear against USDC, against its 90-day mean: long); *exchange flows* (coins leaving exchanges over 7 days, ranked in a year: long).
11. *The book's own run*: the book at 1.25 times its size when its last 60 days made money, 0.75 times when not.
- Ideas 4, 5, 6, 7, 10 and 11 exist on the old years and are **chosen there** (Sharpe before costs 0.6 or more, both halves the same sign), then tested on 2020-07 on. The others are **chosen on data to 2024** (1.0 or
  more, same sign in three quarters of the years) and tested on 2025-01 on. The first batch showed that a fixed sign can be plainly wrong, so here the choosing years also decide the sign.
- Candidates: *dilution* alone if it passes, and everything else that passes as one. Quarter of the risk. With the four before that makes six: **p <= 0.0083 each**.

### Second batch: the choosing
| Idea | Chosen on | Sharpe before costs | By half or year | |
|---|---|---|---|---|
| users growing / cheap per user / MVRV (about 23 coins) | old years | -0.08 / 0.18 / -0.51 | +1.0 -1.0 / +0.5 -0.0 / -1.4 +0.1 | fail |
| spot buyers | old years | 0.69 | -0.1 +1.3 | fail |
| dollar premium | old years | 0.55 | +1.4 +0.1 | fail |
| **exchange flows** | old years | 0.95 | +2.0 +0.1 | **pass** |
| the book's own run | old years | 5.9% a month but a -36% fall | Sharpe 1.59 against 1.80 | fail |
| dilution | to 2024 | 0.89 (0.59 after costs) | -0.1 +0.9 +1.0 +0.7 +1.6 | fail (1.0 needed) |
| turnover for its size / size | to 2024 | 0.75 / 0.36 | +1.8 -0.4 +1.8 -0.9 +2.2 / +2.0 -1.0 +1.2 -1.2 +1.8 | fail |
| other exchanges pay more / coin-margined funding | to 2024 | -0.10 / -1.15 | -4.4 -0.5 -0.2 +2.1 +0.1 / -4.4 -1.2 +0.1 | fail |

- *Dilution* was looked at again on data to 2024 after it had missed the bar: 0.7-1.0 before costs and 0.3-0.7 after, at every window from 30 to 365 days, correlation with the book 0.1. Real perhaps, but
  weak: the mean of the windows has 0.82, so the bar is missed again and it is **not a candidate**. Its 2025-26 is shown below for information only and cannot make it one.
- So one candidate is left, the fifth: the book with a quarter of the risk in *exchange flows*, tested once on 2020-07..2026-05-23 (p <= 0.01).
- **Test of *exchange flows* (2020-07..2026-05-23, once): failed.** Book with a quarter in it 6.6% a month and a -30% fall, without it 7.0% and -25%; Sharpe -0.07 at equal volatility, p 0.67. Alone it made 0.1% a month.
- *Dilution*, for information: alone -4.2% a month in 2025-01..2026-05, so stopping at the bar cost nothing.
- **A1 looked at closely** (`rounds/t11.py`). 2018 +44%, 2019 +82%, January to June 2020 +80%. In the same time holding BTC made -0.2% a month (worst fall -83%) and the liquid coins held equally -3.4% a month (worst fall -97%). Longs and shorts
  earned about the same. At 3x costs 3.6% a month. With a random 15% of the coins missing 5.1-5.4%. Only coins above $5M a day: 3.6%, fall -37%. **Only its longs, since most of its shorts could not be made then: 1.2% a month, fall -77%.**
  Its best five days made a third of the profit (3.7% a month without them); all are rallies of the whole market (2 April 2019, 14 January 2020), none a bad price. Slippage was worked out from the real turnover (27 bps for coins with
  $1-2M a day).

## Result: nothing accepted
| Candidate (a quarter of the risk; tested once) | Test | Average month, with / without | Worst fall | Luck p (needed) |
|---|---|---|---|---|
| Five candle ideas chosen on 2017-2020 | 2025-26 of 2020-26 | 4.7% / 5.0% | -30% / -26% | 0.86 (0.0125) |
| The 50 settings picked again (replaces the book) | 2024-01..2026-11 | 5.4% / 5.8% | -30% / -26% | worse |
| Resting sellers | 2025-01..2026-11 | **6.0% / 5.0%** | -26% / -26% | 0.16 (0.0125) |
| Futures premium followed | 2025-01..2026-11 | 4.6% / 5.0% | -29% / -26% | 0.67 (0.0125) |
| Exchange flows | 2020-07..2026-05 | 6.6% / 7.0% | -30% / -25% | 0.67 (0.01) |

- 32 ideas, 3 knobs of the app's strategy and the guard. White's check: p 0.77 for the best of all 142 variants stored since the sixth search.
- **The version in the app stays as it is.** What this search adds is not more profit but a better reason to trust it: on 31 months nobody had looked at, it earned 5.8% a month with its settings untouched.
- *Resting sellers* made all of its gain in 2025 and lost in 2026, so it is not worth a place in the app either.

## Reproduce
```
for i in 0 1 2 3 4 5; do python3 fetch_old.py $i 6 & done; wait; for o in 0 8 16; do python3 old_panel.py $o & done; wait
python3 fetch_spot.py; for i in 0 1 2; do python3 fetch_depth.py $i 3 & done; wait; for i in 0 1 2; do python3 fetch_index.py $i 3 & done; wait; python3 fetch_dated.py
git clone --depth 1 https://github.com/coinmetrics/data cm; python3 fetch_cm.py cm; DATA=data/old0 python3 fetch_cm.py cm
export PYTHONPATH=.; DATA=data/old0 python3 rounds/t1.py; DATA=data/old0 python3 rounds/t11.py; python3 rounds/t8.py; python3 rounds/t12.py
```
