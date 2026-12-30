# Atlas: strategies, theories, platforms
Collected on 30 December 2026 for the twenty-third search ([PROTOCOL23.md](PROTOCOL23.md)): what people trade on, why it should pay, what others found lately, and what became of it here. Search numbers are the `PROTOCOL` files. What others found is theirs and was not checked here unless it says so.

**In short.** Nearly everything that can be read from a coin's own price and volume is in the bot already or was tried and adds nothing. The best recent sources say the same: what is left is thin, dies of costs, or needs data others do not look at. For this bot that leaves four things worth testing: **trading a few minutes sooner, trading cheaper, notices of exchanges, and more to learn from.** Only the first of them passed; it is in the app since 0.30.0.

Signs: ● in the app, ○ tried here without success, – not tested here (and why).

## 1. Going on: trend and momentum
| | Idea | Why it should pay | Found |
|---|---|---|---|
| ● | Strong coins against weak ones, over days to months | slow news, followers | one of the readings of the models and of the daily book. A factor that did it well in print is gone once its look-ahead is corrected ([CTREND](https://arxiv.org/abs/2611.01951)) |
| ● | Trend of each coin | the same | in the daily book; riding single trends alone made 1-3% a month at a fall of 25% (4) |
| ○ | Breakouts, volume surges | stops and followers | below their costs (4) |
| ○ | Bitcoin leading the others | slow followers | below its costs (4) |
| ○ | Networks of coins that lead each other | the same | peers are among the readings; in print random networks did better than the drawn ones ([1](https://arxiv.org/pdf/2308.11294), [2](https://gurufinanceinsights.substack.com/p/the-research-desk-network-momentum)) |
| ○ | Pumps, ridden or sold | gamblers | too noisy (3, 9); who starts them knows more ([1](https://arxiv.org/pdf/2605.09431), [2](https://cryptoslate.com/how-crypto-futures-markets-are-feeding-scam-coin-insider-pump-and-dumps/)) |

## 2. Coming back: reversal and pairs
| | Idea | Why it should pay | Found |
|---|---|---|---|
| ● | Hours-long reversal of moves others do not share | paid for giving liquidity | in the models; alone below its costs (2, 4) |
| ○ | Resting orders far below the price, for crashes | forced sellers | 7-9.5% a month to 2024, then +.2% (4) |
| ○ | Pairs, coins that ran ahead of their peers | the same | a sleeve of search 8 and 9; another log: dead after costs ([alpha-research](https://github.com/bryanvine/alpha-research)) |
| ○ | Bouncing back after liquidations | forced sellers | no stable warning, no gain ([1](https://arxiv.org/pdf/2607.27070), [2](https://arxiv.org/pdf/2608.03616v1), [3](https://papers.ssrn.com/sol3/papers.cfm?abstract_id=7718598)); liquidation maps are a coin flip ([test](https://dev.to/deanding/coinglass-liquidation-heatmap-guide-2026-advanced-reading-backtested-rules-and-api-integration-18hi)) |

## 3. Being paid to hold: funding, basis, options
| | Idea | Why it should pay | Found |
|---|---|---|---|
| ● | Short who pays much funding, long who pays little | crowded longs | in the daily book and the models; faded since 2021 (6) |
| ○ | Spot against perp, hedged | the same | 0% a month in 2025-26 (5); funds call it crowded ([index](https://blog.1token.tech/crypto-quant-strategy-index-xiv-june-july-2026/)) |
| – | The same between two exchanges | different crowds | 3-12% a year on large coins, says a vendor ([1](https://tierzero.dev/blog/hyperliquid-funding-rate-arbitrage-cex)); too little, needs two accounts |
| ○ | Selling options | fear | the premium was in the index, not in real quotes (5); decayed to nothing ([log](https://github.com/bryanvine/alpha-research)) |
| – | Price pinned to "max pain" on expiry days | dealers' hedges | fails ([1](https://cryptodaily.co.uk/2026/06/bitcoin-options-max-pain-failure-10b-expiry-72k)) |
| – | High borrowing fee means lower returns | shorts who know | no study on coins found; Bybit shows today's borrowing only, no history |

## 4. Who trades when: microstructure
| | Idea | Why it should pay | Found |
|---|---|---|---|
| ● | **Being there before the crowd of the full hour** | thousands of bots act on closed hourly candles | 80% more trading in the first 10 seconds of an hour ([quarter-hour effect](https://arxiv.org/abs/2607.09426)); search 16: prices go the bot's way at once after the hour. **Passed** (23): three minutes before the hour, +65% instead of +53% a month in the backtest at Max with $200 in 2025-2026, and 3.4 bps cheaper in Bybit's own trades. In the app since 0.30.0 |
| ○ | Where the order stands in the book | queue, spread | papers on fills ([1](https://arxiv.org/pdf/2607.28323), [2](https://arxiv.org/html/2612.43433), [3](https://arxiv.org/html/2502.18625v1), [4](https://arxiv.org/pdf/2307.04863)); order flow saves about 13% of slippage ([log](https://github.com/bryanvine/alpha-research)). A step better than the best bid or ask cost .7 bps less than a step better than the last price in 2021-2024, but nothing less in 2025-2026, on Binance and on Bybit (23) |
| ○ | Buyers against sellers, trade counts, trade sizes | someone knows | no gain (15, 22) |
| – | Buyers against sellers in the first seconds of each quarter hour | slow, large orders | half a basis point before costs in the [same paper](https://arxiv.org/abs/2607.09426): too thin |
| ○ | The order book for the next hours | the same | no gain (15) |
| – | Market making | the spread | needs rebates and speed the account does not have |
| – | Copying large wallets | someone knows | helps for one second ([1](https://arxiv.org/pdf/2611.05218), [2](https://arxiv.org/abs/2608.04373)); copying whales lost 13.6% in 14 months ([test](https://quantumflow.tech/learn/hyperliquid-whale-tracking/)) |

## 5. Things that happen: events
| | Idea | Why it should pay | Found |
|---|---|---|---|
| ○ | **Notices of exchanges** (delisting, warning, listing) | holders must sell; news read late | much of the fall comes after the first hour: [study](https://getcoinsight.com/en/research/exchange-announcement-study), tables of dated notices [1](https://github.com/pianist161/crypto-exchange-listings), [2](https://github.com/ticklisting/crypto-exchange-listings), [listing pumps](https://github.com/jhonnyisaacc/listing-pump-study). Here: real, but some 30 a year, nothing left in the book (23) |
| – | **Large token unlocks**, short in the week before | insiders sell | -7.6% against Bitcoin before unlocks of 10% and more ([study](https://github.com/nvinnikov/token-unlock-study), [paper](https://papers.ssrn.com/sol3/Delivery.cfm/6632838.pdf)); some 25 a year, too rare like the notices |
| ○ | Shorting new listings | early holders sell | right on average, too noisy (2, 3, 9) |
| ○ | Volatility and hours of the US session | news hours | volatility, no direction ([1](https://www.mdpi.com/1911-8074/19/9/707), [2](https://papers.ssrn.com/sol3/papers.cfm?abstract_id=7384239), [3](https://www.sciencedirect.com/science/article/pii/S1544612326014601)); hours and weekdays failed (4) |
| – | Flows of the funds (ETF) | slow money | do not foretell weekends ([1](https://arxiv.org/pdf/2612.02319)); two coins only |
| – | Moon phases | none | nothing ([1](https://papers.ssrn.com/sol3/papers.cfm?abstract_id=5867668)) |

## 6. News, crowds, chains
| | Idea | Why it should pay | Found |
|---|---|---|---|
| – | News read by a language model | read faster | many stories: lower returns, new stories: higher ([1](https://papers.ssrn.com/sol3/papers.cfm?abstract_id=6805101)); no archive of old news here, and a model has read the outcome |
| – | Letting language models trade | reasoning | most lost 40-60% in a public contest ([1](https://www.traderank.ai/alpha-arena-leaderboard)) |
| ○ | Many accounts long, open interest | crowds are late | weak alone (7), read by the models since |
| ○ | Supply, activity, stablecoins, index prices | value, flows | failed their test (8) |
| – | Coins moving to exchanges, wallets of market makers | someone sells | only news stories, no test found |
| – | Odds of prediction markets | crowd wisdom | foretell volatility only ([1](https://arxiv.org/html/2604.01431v1)) |

## 7. Machines that learn
| | Idea | Found |
|---|---|---|
| ● | Trees and networks on many readings, all coins together, learning every four hours | the engine of the app |
| ○ | More rows to learn from, more models of the same kind | search 14 saw a small gain and left it for the time it takes. Here: foresees a little more, earned less in 2022 and 2024 (23) |
| ○ | A second stage, other horizons, other kinds of networks, weekly refits | no gain (13, 15, 19, 21, 22) |
| – | Formulas invented by a language model | Sharpe 1.55 in 2024-26 on small coins ([1](https://arxiv.org/html/2604.26747v1)), far below the engine |
| – | One network from data to positions | [AllocFlow](https://arxiv.org/pdf/2611.19937); far more data and machines than here |
| – | Large pre-trained price models | fail in trading ([1](https://arxiv.org/pdf/2611.12141), [2](https://arxiv.org/pdf/2608.03259), [3](https://arxiv.org/abs/2508.02739)) |
| – | Single coins an hour ahead | no better than the mean ([1](https://www.tandfonline.com/doi/abs/10.1080/14765284.2026.2753973)), dies of costs ([2](https://arxiv.org/html/2606.00060v1), [3](https://arxiv.org/pdf/2608.25348)); Sharpe 9.75 before costs, nothing above 1.2 bps ([4](https://github.com/IliassSjm/crypto-perps-alpha)) |
| – | Weighting the past for what is ahead | ideas only ([1](https://arxiv.org/pdf/2606.15701), [2](https://arxiv.org/pdf/2407.20352)) |

## 8. Theories
| | Theory | Found |
|---|---|---|
| ○ | Wyckoff, SMC and ICT, market profile, Dow, harmonic patterns, Gann, volume spread analysis, Ichimoku, point and figure, pitchfork, Wolfe waves, Renko, order flow | 279 + 72 readings by the textbook: nothing that lasts (21, 22) |
| ○ | 60 classic indicators | the same (21) |
| ○ | Efficient markets, and that they adapt | what worked in 2021 has faded; why the engine learns as it goes (16) |
| ○ | Herds: coins that all move together | the daily book earns least then (9); undecided on other years, not in the app |
| – | Bubbles that end at a computable time (LPPLS) | no better than volatility ([1](https://github.com/SaikiK12/T/pull/127)) |
| – | Path signatures, topology, roughness | tell quiet from wild times, not up from down ([1](https://nhsjs.com/2026/path-signatures-for-regime-detection-in-cryptocurrency-markets-a-rough-path-framework-using-spot-perpetual-basis-and-funding-rates/), [2](https://arxiv.org/html/2612.19077), [3](https://arxiv.org/pdf/2604.13311)) |
| ● | How much to bet (Kelly, volatility targets, risk by forecast) | in the optimiser; [portfolios from probabilities](https://www.sciencedirect.com/science/article/abs/pii/S0378437126006473) say much the same |
| – | Grids, doubling after losses | many small gains and one loss of everything; no edge |

## 9. The platform: what Bybit allows and charges
From Bybit's own documentation of 29 December 2026 and its help pages.
- **Fees**: .02% for orders that wait, .055% for those that take. VIP 1 (.018 / .04) needs volume or assets far above this account. The changes of December 2026 concern Pro accounts and market makers. **Paying fees in MNT gives 10% off, but not for orders sent by API** ([FAQ](https://www.bybit.com/en/help-center/article/FAQ-Paying-Trading-Fees-with-MNT)).
- **What a basis point is worth**: at Max with $200 the bot trades 7.3 times its money a day; each basis point less per trade is about 2 to 3 points a month.
- **What the bot's orders cost**: 1.1 bps more than on Binance, in Bybit's own trades of 1,063 coin-days of 2025 and 2026 ([PROTOCOL23.md](PROTOCOL23.md), item 5).
- **Orders**: post-only, orders that the exchange puts at the best price itself (`bboSideType`), a limit on slippage, 500 open orders per coin. A delay for takers applies to some stock and metal contracts only.
- **Data by websocket**: candles of all coins as they form, best prices, trades. The app asks for them one by one, four minutes before the hour.
- **Funding**: at the cap, payment becomes hourly. **Delisting** of a contract: about two days' notice, orders cancelled, positions closed at the mean index of the last half hour ([example](https://announcements.bybit.com/en/article/delisting-of-movrusdt-perpetual-contract--artb671785622e6/)).
- **Interest on the money in the account**: USDT in Flexible Easy Earn can serve as margin ([BYUSDT](https://www.bybit.com/en/help-center/article/How-to-Trade-While-Earning-Yield-from-Flexible-Easy-Earn-BYUSDT-Token-Explained)): about 6.6% a year on the first 100 USDT and 1.6% on the rest, .3% a month with $200. Sure, and small.
- **Being copied**: a lead trader gets 10-15% of followers' profits; needs a public record and followers ([1](https://trustswap.com/exchanges/bybit/copy-trading)).
- New since September 2026: contracts announced but not open yet have the status `PendingOpen`.

## 10. Other platforms
| | Waits / takes | Found |
|---|---|---|
| Bybit | 2 / 5.5 bps | where the bot trades |
| Binance | 2 / 5 | [1](https://feerevo.com/en/articles/binance-futures-trading-fee-usdm-usdc/) |
| Hyperliquid | 1.5 / 4.5 | its vault makes 8-11% a year lately ([1](https://hyperliquidguide.com/ecosystem/hyperliquid-hlp-explained)) |
| Aster | 0 / 4 | [1](https://docs.asterdex.com/product/aster-perpetuals/fees-and-specs/perpetual-fees) |
| Lighter | 0 / 0 | takers and cancels wait 300 ms, 60 requests a minute on the free account ([1](https://docs.lighter.xyz/developers/reference/rate-limits), [2](https://cipher-intelligence.io/blog/lighter-dex-zero-fees-review/)) |
| MEXC | dearer by API since June 2026 | [1](https://www.mexc.com/announcements/article/introducing-api-futures-trading-on-mar-31-2026-17827791534551) |

What the same book would bring at such fees is worked out in search 23, for information: fewer coins, wider spreads and the risk of the venue itself are not in it.
