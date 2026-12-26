# Turtles and Elliott waves study

The numbers in [docs/turtle-elliott-study.md](../../docs/turtle-elliott-study.md): the Turtle
systems (1, 1 filtered, 2, with 1 or 4 units), Turtle Soup and Soup Plus One, and four Elliott
wave setups, through the app's own backtest engine, next to a control (the same signals at a
random later bar within 30 days, the same side).

```sh
# 1. the 1h panel of every Binance USDT-M perpetual (see tools/echobot-backtest)
python3 tools/echobot-backtest/panel.py <downloaded 1h npz files> panel/
# 2. the app's objects, then the harness
make
OBJS=$(ls build/obj/src/{core,net,bybit,indicators,backtest,ai,trading,market,news,auto,notify}/*.o build/obj/src/app/config.o)
g++ -std=c++20 -O2 -Isrc -Ithird_party tools/turtle-elliott-study/classic_backtest.cpp $OBJS -o classic_backtest -lcurl -lssl -lcrypto -lz -lpthread
# 3. every rule and its control on 4h, daily and 1h bars (4 threads; each run takes a minute or two),
#    and the app's own library strategies (they must give the chosen rules' numbers)
for tf in 4 24 1; do for m in turtle elliott library; do ./classic_backtest panel $tf $m > $m$tf.tsv; done; done
# 4. the tables: every family's best rules, then one rule per family chosen on 2020-23 over all bar lengths
python3 -I tools/turtle-elliott-study/analyse.py turtle4.tsv turtle24.tsv turtle1.tsv elliott4.tsv elliott24.tsv elliott1.tsv
python3 -I tools/turtle-elliott-study/chosen.py 4:turtle4.tsv 24:turtle24.tsv 1:turtle1.tsv 4:elliott4.tsv 24:elliott24.tsv 1:elliott1.tsv
```
