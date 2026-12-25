# Eighteenth search: the small orders of a small account
Asked for on 25 December 2026 ("What improvments, sleeves, more profitability can we add?"). The rules below were written down before the candidate was looked at in 2025-26.

**What was seen before these rules**
- The app as it is at Max, a month in 2025-01..2026-11 by the size of the account: $200 43.3%, $500 50.2%, $1,000 52.2%, $3,000 52.4%. So Bybit's smallest order of 5 USDT costs a $200 account 9 points a month.
- **The engine on stocks, gold and oil** (`rounds/d2.py`; April to August 2026, 91 contracts, about 57 an hour; September to December stays unseen): the app's models, which know coins alone, said a little in April and May (rank correlation with the next 12 hours .129, .058) and hardly anything after (.011, .016, .014). Traded alone at Normal by the app's optimiser: +0.02% a day before costs, -0.06% after them, at market -0.15%. Nothing to add. Models fitted on these contracts themselves need more than their one year.
- **Small orders, on the choosing years only** (`rounds/d1.py choose`, 18 runs, $200 at Max with limit orders). The app changes a position it holds when at least 5 USDT and 20% of it are missing or too much. A month | Sharpe | worst fall, 2021-07..2023-12 and 2024:
  - as it is: 183.3%, 11.80, -15% | 99.3%, 9.37, -21% (a $5,000 account: 185.8%, 12.09, -18% | 100.7%, 10.36, -8%)
  - grow by one smallest order once half of one is missing: 192.7%, 12.02, -18% | 106.8%, 10.11, -14%; from .35 of one on 191.1%, 11.95 | 103.0%, 10.07; from .65 on 189.3%, 11.99 | 103.5%, 10.13
  - **the same, and from 10% off on instead of 20%: 197.4%, 12.01, -21% | 110.6%, 10.15, -15%**; from 0% on 199.1%, 12.06 | 110.7%, 10.13; from 30% on 179.9%, 11.72 | 98.7%, 10.03
  - cut by any amount, not only by 5 USDT or more: 177.0%, 11.67 | 94.8%, 9.20; with the growing by halves 184.3%, 11.90 | 99.0%, 9.89
  - small positions that are held stay longer: 184.4%, 11.85 | 99.1%, 9.49 with a fifth less trading
  - 10% instead of 20% for a $5,000 account: 190.5%, 12.03 | 102.8%, 10.47; 0%: 185.7%, 11.78 | 99.6%, 10.20 with three times the orders

**The first candidate was replaced before any test** (it is the line in bold above). Counted once more with what is held: it made more mostly by holding more (8.86 times the account against 7.96 as it is and 8.25 for $5,000, in 2024). So a fairer one, on the same choosing years (`rounds/d1.py sides`, 7 runs): where all longs, or all shorts, together hold less than the strategy wants of them, the coins that miss the most of a smallest order grow by one, until that side has its share.
- **from half an order missing on: 189.8%, 11.90, -18% | 101.9%, 9.94, -11%**, held 9.34 | 8.58 times (as it is 8.91 | 7.96); from .3 on 189.8%, 11.91 | 100.6%, 9.99; from .15 on 189.9%, 11.92 | 100.6%, 10.00
- the same the other way round as well (a side that holds too much is cut): 184.2%, 11.73 | 101.3%, 10.00; from .3 on 183.9%, 11.68 | 99.7%, 10.03
- with 10% instead of 20%: 190.1%, 11.91 | 99.7%, 9.96; with cuts 183.4%, 11.66 | 99.4%, 10.12

## The candidate
The app 0.28.0, unchanged but for this: **after the usual changes (at least one smallest order and 20% off), each side, long and short, that holds less than the strategy wants of it is filled up by whole smallest orders in coins it holds already, the most missing first and only where at least half an order is missing, until less than half an order of its share is missing.**

## Accept if all of this holds, 2025-01..2026-11 (`rounds/d1.py test`, run once)
1. $200 at Max: a higher Sharpe than the app's rule, luck p <= .05 (20-day blocks), with limit orders as simulated and with the price 2 bps through them.
2. $200 at Max: more a month in 2025, in 2026 and from June to November 2026.
3. $200 at Max: worst fall at most 3 points deeper.
4. It does not live from holding more: all positions together on average at most 5% over those of the $5,000 account as it is, and in the fullest hour at most 5% over the app's rule.
5. Nobody pays for it: $100, $500, $1,000 and $5,000 at Max and $200 at Normal make at most half a point a month less than now.

1 to 21 December 2026 is reported only.

## Log
- **The test** (`rounds/d1.py test`, once; a month | Sharpe | worst fall, 2025-01..2026-11):
  - $200 at Max: **46.2%, 5.99, -26%** against 43.2%, 5.51, -26% with the app's rule (luck p .020); with the price 2 bps through 43.2%, 5.71, -27% against 40.2%, 5.22, -28% (p .015). 2025 60.1% against 55.8%, 2026 32.4% against 30.6%, June to November 2026 20.6% against 17.3%. **1, 2 and 3 hold.** 1 to 21 December: +3.9% against -2.1%.
  - It holds 7.52 times the account on average ($5,000 account: 7.24, +4%) and 11.83 in the fullest hour (app's rule: 11.38, +4%). **4 holds.**
  - $500 at Max 51.2% against 50.2%, $1,000 52.3% against 52.1%, $5,000 52.2% both (with 760 orders a day instead of 475), $200 at Normal 23.8% against 23.5% (worst fall -28% against -23%). But $100 at Max 51.4% against 52.2%: .8 less, .5 allowed. **5 does not hold.**
- **So it is not accepted as it stands.** It helps where the account times the level is about $360 to $1,000 and does nothing or a little harm below and above. Used only there it would keep every condition, but that range was read off the test itself.
- One account's rounding is one throw of the dice, so the same for the sizes around (`rounds/d1.py around`, 8 more sizes; nothing chosen): seven accounts from $180 to $400 at Max together 47.6% against 44.9% (gain t 2.1), four from $180 to $250 46.4% against 42.9% (t 2.0), three from $100 to $150 47.8% against 47.2% (t .4), $500 and $1,000 51.8% against 51.2% (t .8). A $5,000 account makes 52.3%: what $180 to $400 lose to the smallest order is no luck (t 6.0), and about a third of it comes back.
- Not in the app. To be decided with the user.

**Other things looked at on the same day** ($200 at Max, 2025-01..2026-11, the app as it is: 43.3% a month)
- Limit orders half a basis point cheaper (what deciding within seconds of the full hour might bring at best, see sixteenth search, item 7): 44.7%. Three basis points dearer: 35.1%.
- By the age of the coins, large account at Normal, 2026: those under 60 days old bring .03% a day of .51%: nothing to gain from new listings.
- Bybit's fee discount for paying in MNT (10% on perpetuals) does not count for orders that come through the API, says Bybit's own help page as quoted by a search engine (the page itself cannot be opened from here).
