# Chart patterns study

The numbers in [docs/patterns-study.md](../../docs/patterns-study.md): wedges, triangles, double
tops and bottoms, heads and shoulders and flags, traded on their breakouts through the app's
own backtest engine, next to two controls (the same signals at random nearby bars, and at
random nearby plain breakouts).

```sh
# 1. the 1h panel of every Binance USDT-M perpetual (see tools/echobot-backtest)
python3 tools/echobot-backtest/panel.py <downloaded 1h npz files> panel/
# 2. the app's objects, then the harness
make
OBJS=$(ls build/obj/src/{core,net,bybit,indicators,backtest,ai,trading,market,news,auto,notify}/*.o build/obj/src/app/config.o)
g++ -std=c++20 -O2 -Isrc -Ithird_party tools/patterns-study/patterns_backtest.cpp $OBJS -o patterns_backtest -lcurl -lssl -lcrypto -lz -lpthread
# 3. every rule and its two controls on 4h, daily and 1h bars (4 threads; the 1h run takes about 6 minutes)
./patterns_backtest panel 4 > r4.tsv; ./patterns_backtest panel 24 > r24.tsv; ./patterns_backtest panel 1 > r1.tsv
# 4. the tables: every family's best rules, then the rule chosen on 2020-23 4h bars
python3 -I tools/patterns-study/analyse.py r4.tsv r24.tsv r1.tsv
python3 -I tools/patterns-study/chosen.py tools/patterns-study/analyse.py r4.tsv r1.tsv r24.tsv
```
