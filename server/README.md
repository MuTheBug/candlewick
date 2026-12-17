# Candlewick server: run everything on your VPS

`candlewick-server` runs the Candlewick app's engine on your own Linux server, all
the time: market data, the Auto Trader, the Lab and the AI. The phone becomes the
screen and remote control. Closing the app, a dead battery, or a phone with no
signal interrupts nothing. The server keeps trading, and the app catches up when
it is back.

It is built for slow mobile internet:

- The chart travels as small changes, not as whole pictures. A price tick on the
  forming bar is about 290 bytes (186 compressed). A new bar is about 312 bytes
  (191 compressed). The whole chart is 112 KB (89 KB compressed).
- In an end-to-end test, an update with its headers came to about 600 bytes.
- The app holds one quiet connection that the server answers only when something
  changes.
- Every command carries an id. A command retried after a dropped connection runs
  only once.

## What you need

- **A Linux VPS.** 1 vCPU, 1 GB of memory and 10 GB of disk are enough. Ubuntu 24.04
  LTS or Debian 12/13 are recommended; Ubuntu 22.04, Fedora, Rocky and Alma work too.
- **A location Bybit serves.** Bybit refuses some countries and some data-centre
  regions. The server checks at start-up, and the app shows the answer under
  Settings > Run on my VPS. If it says Bybit refused the location, move to a VPS in
  another country.
- **The Candlewick source code on the VPS** (below).

## Install

Log in to the VPS with SSH, or with your provider's web console. Then run:

```sh
sudo apt-get update && sudo apt-get install -y git     # Fedora/Rocky: sudo dnf install -y git
git clone https://github.com/muthebug/candlewick.git
cd candlewick
sudo sh server/install.sh
```

If the repository is private, clone it with a GitHub access token as the password.
Or download the ZIP on a computer and copy it over with `scp`.

The script does the following:

1. installs the compiler and libraries;
2. builds the server. This takes a few minutes; a 1 GB server gets a temporary swap
   file for the build;
3. creates a `candlewick` system user, whose data lives in `/var/lib/candlewick-server`;
4. installs a systemd service that starts at boot and restarts if it ever stops;
5. opens the port in `ufw` or `firewalld` if one of them is active;
6. prints the pairing code, with a QR code.

Options:

- `--port 9443`: use another port. The default is 8443.
- `--address 203.0.113.7`: the address the phone should use. Use it when the server
  only sees a private address, which is common on AWS, Google Cloud and Oracle Cloud.

## Pair the app

In the app, open **Settings > Run on my VPS**, paste the code and tap **Connect**.
Or scan the QR code with your phone's camera and open the link it shows.

The app shows the server's address and asks you to confirm. It then offers to move
this phone's setup to the server: settings, API keys, strategies and Lab results.
If the phone is trading, the trading moves too. The phone stops trading at the
moment it hands over, so your account is never traded from two places at once.

From then on everything runs on the server. The app shows a VPS chip, and the
connection status, at the top of the screen.

## Your notifications

While paired, the app keeps one light connection to the server. It shows trades,
problems and daily summaries as notifications, even when the app is closed.

If the phone is off, or Android stops the app, the server keeps trading. The alerts
wait on the server (the last 200 are kept) and arrive when the phone is back.

For alerts that reach you anywhere, also set up **Telegram alerts** in the app's
Settings. The server then sends them to Telegram itself.

## Security

- **Encrypted, and only to your server.** The app talks to the server over HTTPS
  with the server's own key, and the app pins that key (the `pin` in the code).
  Nobody in between can read or change what you send. Another server cannot
  pretend to be yours.
- **Keep the pairing code private.** It contains the access token, a 256-bit secret
  that controls your trading. To unpair every phone, run:

  ```sh
  sudo runuser -u candlewick -- candlewick-server new-token --data /var/lib/candlewick-server
  sudo systemctl restart candlewick-server
  sudo candlewick-pair     # pair again with the new code
  ```

- **Wrong tokens are blocked.** After 30 wrong tokens from one address in 15
  minutes, that address is blocked.
- **Bind your Bybit API key to the VPS's IP address**, in Bybit's API key settings.
  A stolen key then cannot be used anywhere else. Never enable withdrawals on a key.
- **Your data is private to the service.** The server's files, including the API
  keys, are readable only by the `candlewick` user. The service runs with
  systemd's sandboxing: it cannot write outside its data folder.

## Day to day

| What | Command |
|---|---|
| Is it running? | `systemctl status candlewick-server` |
| Follow the log | `sudo journalctl -u candlewick-server -f` |
| Show the pairing code again | `sudo candlewick-pair` |
| Update to a new version | `cd candlewick && git pull && sudo sh server/install.sh` |
| Stop | `sudo systemctl stop candlewick-server` |
| Start | `sudo systemctl start candlewick-server` |
| Remove (keeps your data) | `sudo sh server/install.sh --uninstall` |

Update the server when you update the app: the app says so at the top when the server
is older, and Settings > Run on my VPS shows this command with a copy button. An older
server lacks the newer charts and balance checks, the Odds tab needs 0.9.0 (0.9.1
to take the Odds trader over when your setup moves to the server), and the risk setup
and a tapped position opening its strategy's chart need 0.10.0. On 0.10.0 the risk setup
runs on the server (it sets the risk again when the balance moves, also while the phone is
off), and the VPS notification's status line names its mode. 0.11.0 brings the Odds loss control:
the Odds chart and the Odds trader use a tight stop (0.75 day moves) by default and rest a market for
48 hours after a losing trade; an older server keeps trading with the wide stop (1.5 day moves),
where one broken call costs about five kept ones. The stop and the rest are set in the app's Odds
tab (or with `watchStop` and `watchPause` in the settings). 0.12.0 brings the Gainers radar and the
Gainers trader (the app's Gainers tab): the server reads the radar every hour, buys the setups and
moves the trailing stops while the phone is off, and the VPS status line names it when it runs. It
moves to the server with your setup like the Odds trader; a server older than 0.12.0 has none, so
the phone stops it on the way and the tab offers the update command. 0.13.0 moves the Odds target
on 1h bars and longer from 0.3 to 0.6 day moves (shorter bars keep 0.3): on 2024-2026 history it
made about four times as much a call. An older server keeps the near target, and the Odds tab says
so under the stop. 0.14.0 brings the Echo trader (the app's Echo tab): echobot's daily trend book on a
budget of its own, rebalanced at 00:05 UTC on the server while the phone is off, named in the VPS
status line when it runs. It moves to the server with your setup; a server older than 0.14.0 has
none, so the phone stops it on the way (its positions stay open) and the tab offers the update command. 0.15.0 brings
the Forecast chart (candles, market structure, Wyckoff phases and a line 8 bars ahead); on an older
server its tile in the chart-type menu offers the update command. 0.16.0 brings the Echo trader's
profit lock (Off, Half or All on the Echo tab), which sets new profit aside at each daily rebalance
and can move it to the Funding wallet. On an older server the panel offers the update command. 0.17.0 brings
the Fibonacci cluster and MTF support / resistance indicators and their four built-in strategies (the
Lab and the Auto Trader use them); an older server does not list them, and the phone's indicator list
says so with the update command. 0.18.0 brings the Chart patterns indicator (wedges, triangles, double
tops and bottoms, heads and shoulders, flags) and its five built-in strategies; on an older server the
indicator list says so the same way. 0.19.0 brings the Turtle channels and Elliott waves indicators
(wave counts drawn with their numbers) and their 11 built-in strategies; an older server lacks them
and the indicator list says so the same way. 0.20.0 makes the Auto Trader's scan search only the
trend rules on 4h and daily candles by default (the one group that held up in
[docs/tuning-study.md](../docs/tuning-study.md)); an older server keeps searching everything, and
the phone's **How it trades** says so with the update command.

`git pull` updates the branch your copy was cloned from. If the server's code came from
another branch, fetch and switch to it first, for example
`git fetch origin <branch> && git checkout <branch> && git pull`, then run the install
script. Your data, keys and pairing stay as they are.

When you stop or update the server, trading pauses and carries on when it starts
again. Open positions keep their stop-loss and take-profit orders on Bybit
meanwhile. The app also says so in its notifications.

## Firewalls

The port (8443 by default) must be reachable from the internet. The script opens
it in `ufw` or `firewalld`. Many providers also have a firewall of their own:

- **AWS (EC2, Lightsail):** add an inbound TCP rule for the port to the security
  group, or under Networking.
- **Google Cloud:** add a VPC firewall rule for the port.
- **Oracle Cloud:** add an ingress rule to the subnet's security list. Its Ubuntu
  images also block ports in iptables:
  `sudo iptables -I INPUT -p tcp --dport 8443 -j ACCEPT && sudo netfilter-persistent save`
- **Hetzner, DigitalOcean, Vultr and others:** only if you turned on their cloud
  firewall.

If the app says it cannot reach the server, test the port from another network:
`curl -k https://YOUR-VPS-IP:8443/v1/hello` should answer `401` (unauthorized),
which means the server is reachable.

## How it works

The server is the same C++ engine the Android app runs, behind a small HTTPS API.
Every request needs the access token.

| Endpoint | What it does |
|---|---|
| `GET /v1/hello` | Version, uptime, and whether Bybit can be reached from the server |
| `POST /v1/call` | One engine command, JSON in and out. With `X-Request-Id`, a retried command runs once |
| `GET /v1/sync` | Long poll. Returns the app's state when it changes, and the chart as changes against the frame the phone already has (a binary `CWS2` message) |
| `GET /v1/events` | Long poll. Returns trades, problems and daily summaries for notifications, with a one-line status |
| `POST /v1/import` | Takes a phone's setup, then restarts the engine with it |

Market prices come from Bybit's WebSocket stream. The server speaks WebSocket
itself when the system's libcurl was built without it, as on Ubuntu 24.04 and
Debian 12. If a network blocks the stream, the server polls the newest bars over
REST every few seconds instead.

## Run it by hand

```sh
make server      # needs g++ 11+, libcurl, OpenSSL 3 and zlib development files
./build/candlewick-server --data ~/candlewick-server --port 8443
./build/candlewick-server pair --data ~/candlewick-server
```

Without `--data`, the server keeps its data in `$CANDLEWICK_SERVER_DATA`. If that
is not set, it uses `/var/lib/candlewick-server` when run as root, and otherwise
`~/.local/share/candlewick-server`.
