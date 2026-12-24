# The safeguards: hedge guard and emergency stop (0.27.0), stake and alarm (0.28.0)

The book holds as much long as short, so a crash hurts it little: what the longs lose the shorts win. Two things can still ruin an account.

1. **The hedge goes away.** In a flash crash an exchange may close winning shorts by force (auto-deleveraging) to cover other traders' losses. The longs then
   fall with nothing against them. On 10 October 2025 several exchanges did.
2. **A long run of losses**, for which no backtest is a guarantee.

The hedge guard and the emergency stop are for these two. Both are on from 0.27.0 on, also in a strategy that was running before, and each can be switched off in the Strategy tab. Against what neither can stop, 0.28.0 takes the stake out,
and it calls its owner when it cannot do its work.

## Hedge guard
**Rule.** When the exchange closes 5% or more of one side by force, the same share of every position on the other side is closed at market, at once, the largest
first. Its waiting orders are cancelled, and nothing is opened before the next full hour that is at least ten minutes away. Less than 5%: the next rebalance
evens it out. What the owner closes by hand is not a reason to act.

**How it knows.** The app and the server read the account every three seconds. Bybit marks what it closed by itself: `execType` `AdlTrade` or `BustTrade`, or
`createType` `CreateByLiq`, `CreateByAdl_PassThrough` or `CreateByTakeOver_PassThrough`.

**Why this rule** (`rounds/b1.py`, `rounds/b2.py`). A $200 account at Max, with the positions the engine held in twelve hours of the hardest crashes since 2021 and the
prices minute by minute. In every second minute of those hours a part of the shorts is closed by force, the largest gains first. A cut costs 2%. What is left
of 1.00 at the end of the hour, in the worst minute of all, and the share of the minutes after which nothing is left:

| | No guard | Cut at once | 1 minute later | 2 minutes later |
|---|---|---|---|---|
| **Max**, all shorts closed | **0.00**, 17.5% | 0.72, none | 0.40, none | **0.00**, 0.3% |
| Max, half of them | **0.00**, 2.3% | 0.81, none | 0.70, none | 0.62, none |
| **Normal**, all shorts closed | **0.00**, 2.0% | 0.86, none | 0.70, none | 0.57, none |
| Normal, half of them | 0.77 | 0.91 | 0.85 | 0.81 |
| **Low**, all shorts closed | 0.77 | 0.93 | 0.85 | 0.78 |

- The same share of every long was better than as many USDT of the largest longs, which left nothing in some minutes at Max.
- Seconds count: at Max a cut two minutes late can be too late.

## Emergency stop
**Rule.** When its money has been 40% below its high (or 30%, 50%, or off) for five minutes, everything is closed at market and the strategy stops until it is started by
hand. It then measures from what it has, and only the money it trades with: what was set aside does not count (since 0.28.0). A high counts when it has lasted five minutes too, so that a jump of a minute is neither a high nor a fall. More
or less budget moves the high by the same percentage. It does not give up until everything is closed.

**Why 40%** (`rounds/b3.py`). Hour by hour from July 2021 to November 2026, how often it would have acted:

| | $100 | $180 | $200 | $220 | $500 | $1,000 | $5,000 |
|---|---|---|---|---|---|---|---|
| Deepest fall at Normal | -44% | -24% | -24% | -22% | -16% | -15% | -15% |
| Deepest fall at Max | -38% | -53% | -37% | -33% | -30% | -30% | -29% |
| At -30%, Max | 4 times | 4 times | once | twice | never | never | never |
| **At -40%, Max** | never | once | never | never | never | never | never |
| **At -40%, Low / Medium / Normal / High** | 2 / 1 / 1 / 1 | never | never | never | never | never | never |
| At -50%, Max | never | once | never | never | never | never | never |

- At 30% it would have sold in falls the strategy came back from: at Max a fifth of the final money of a $180 to $220 account. At 40% it hardly ever acted, and
  cost next to nothing (at worst a tenth: $100 at Low).
- **Five minutes**: inside the crash hours the account at Max was down up to 19% for a minute, but no more than 15% for five in a row.
- It is for a slow loss. A crash with the hedge gone is over sooner than five minutes: that is the hedge guard's.

## Taking the stake out
**Rule.** Once its trading money is twice what was put in, what was put in is set aside and never traded again. On a real account it moves to the Funding wallet, if the API key may (Account Transfer). The strategy goes on with what it made. It
happens once; money added later has to double again. On until it is switched off.

**What it costs** (`rounds/c3.py stake`). $200 at Max, every day of the past as a start, hour by hour:

| | July 2021 to 2024 | 2025 to November 2026 | 2026 only |
|---|---|---|---|
| Days until the stake is out, the middle of all starts | 26 | 44 | 57 |
| It is out after 60 / 91 / 182 days | 98% / 100% / 100% | 61% / 92% / 100% | 39% / 82% / 100% |
| After 182 days, all left in (middle of all starts) | $27,153 | $2,261 | $1,481 |
| After 182 days, the $200 that are safe and the rest | $14,457 | $1,202 | $885 |

- Half of the trading money leaves, so half of what it would have gone on to make does too. **This is an insurance, not a way to more profit.** In the backtest nobody needed it: after half a year no start was under $200 either way.
- It is for what no backtest holds: a crash with the hedge gone while nobody is there, forecasts that stop working, an exchange that fails.
- Until it is out, all of the stake is at risk. In 2026 that took two months in the middle, and after 30 days one start in six was under $200.

## The alarm
Its positions have no stops, so somebody has to be there. What they did at Max when left alone, with the server or the key dead, from every seventh hour of January 2025 to November 2026 (`rounds/c3.py left`; at Normal about half of it): after a day one in a hundred
had lost 9%, the worst 27%; after three days 21% and 46%; after a week 28%, and ten of 2,373 had lost everything. So the phone rings like an alarm clock:
- when the server has not answered for five minutes while the phone itself is online (and again every hour), but only while it trades or holds positions. Asleep, the phone looks about every quarter of an hour;
- when Bybit does not accept the key, the account cannot be read for ten minutes, no order goes through, a rebalance is 90 minutes late or the disk is full. A key that is not tied to an IP address ends after three months, which it says 14, 7, 3 and
  1 days before;
- when the emergency stop acted.

A phone that is off, or without internet, cannot ring. Nor can it when Android keeps the app from it: the app says so.

## What they cannot do
- Act when the app or the server is off, or when Bybit does not answer.
- Be faster than the market: Bybit takes ten orders a second, so the guard needs from a few seconds to half a minute, and in a crash orders fill badly.
- Bybit was not reachable where this was built. The forced closes were tried against a stand-in for its interface (`tests/test_orders.cpp`), not on the exchange.
- The replays are twelve hours of the past. The next crash may be worse.

They make a total loss less likely, not impossible. Lower risk does more than either.
