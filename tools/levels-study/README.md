# Levels study

The numbers in [docs/levels-study.md](../../docs/levels-study.md): Fibonacci clusters and
multi-timeframe support / resistance, measured with the app's own backtest engine.

```sh
# 1. the 1h panel of every Binance USDT-M perpetual (see tools/echobot-backtest)
python3 tools/echobot-backtest/panel.py <downloaded 1h npz files> panel/
# 2. the app's objects, then the harness
make
OBJS=$(ls build/obj/src/{core,net,bybit,indicators,backtest,ai,trading,market,news,auto,notify}/*.o build/obj/src/app/config.o)
g++ -std=c++20 -O2 -Isrc -Ithird_party tools/levels-study/levels_backtest.cpp $OBJS -o levels_backtest -lcurl -lssl -lcrypto -lz -lpthread
# 3. every rule and its placebo on 1h, 4h and daily bars (4 threads; the 1h run takes about 15 minutes)
./levels_backtest panel 1 > r1.tsv; ./levels_backtest panel 4 > r4.tsv; ./levels_backtest panel 24 > r24.tsv
# 4. the tables
python3 -I tools/levels-study/analyse.py r1.tsv r4.tsv r24.tsv
python3 -I tools/levels-study/by_kind.py tools/levels-study/analyse.py bounce r4.tsv
python3 -I tools/levels-study/chosen.py tools/levels-study/analyse.py r1.tsv r4.tsv r24.tsv
```
