# Tuning study

The numbers in [docs/tuning-study.md](../../docs/tuning-study.md). It tests the tuning loop
itself, walk-forward: every month it chooses strategies from earlier months only and trades the
month after. It runs every library strategy on every coin with the app's own backtest engine.

```sh
# 1. the 1h panel of every Binance USDT-M perpetual (see tools/echobot-backtest)
python3 tools/echobot-backtest/panel.py <downloaded 1h npz files> panel/
# 2. the app's objects, then the harness
make
OBJS=$(ls build/obj/src/{core,net,bybit,indicators,backtest,ai,trading,market,news,auto,notify}/*.o build/obj/src/app/config.o)
g++ -std=c++20 -O2 -Wall -Wextra -Isrc -Ithird_party tools/tuning-study/library_scan.cpp $OBJS -o library_scan -lcurl -lssl -lcrypto -lz -lpthread
# 3. every library strategy on every liquid coin on daily, 4h and 1h bars (about 2 minutes on 4 cores):
#    out/lib{24,4,1}.npy = trades, R, R^2, longs, long R and wins by strategy x coin x month of entry
mkdir -p out; for tf in 24 4 1; do ./library_scan panel $tf out/lib$tf; done
# 4. the 544 ways of choosing, walk-forward (choose on 2022-23, read 2024-26 once)
python3 -I tools/tuning-study/walkforward.py out
# 5. the trend rules as one fixed set, by year and side, against the other rules
python3 -I tools/tuning-study/trend_family.py out
# 6. the trend rules on the most traded coins, and choosing among them on the top 20
python3 -I tools/tuning-study/liquid.py out panel
```
