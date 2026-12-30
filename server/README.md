# Candlewick server: run everything on your VPS

`candlewick-server` runs the Candlewick app's engine on your own Linux server, all
the time: market data, the strategy and the AI. The phone becomes the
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

An update keeps both as they are.

## Pair the app

In the app, open **Settings > Run on my VPS**, paste the code and tap **Connect**.
Or scan the QR code with your phone's camera and open the link it shows.

The app shows the server's address and asks you to confirm. It then offers to move
this phone's setup to the server: settings, API keys and the strategy.
If the phone is trading, the trading moves too. The phone stops trading at the
moment it hands over, so your account is never traded from two places at once.

From then on everything runs on the server. The app shows a VPS chip, and the
connection status, at the top of the screen.

## Your notifications

While paired, the app keeps one light connection to the server. It shows trades,
problems and daily summaries as notifications, even when the app is closed.

If the phone is off, or Android stops the app, the server keeps trading. The alerts
wait on the server (the last 200 are kept) and arrive when the phone is back.

The phone **rings like an alarm clock** when the server has not answered for five minutes
while the phone itself is online, or when the strategy cannot do its work (Bybit does not
accept the API key, no order goes through, the disk is full). `sudo reboot`, or a restart at your
provider, usually brings a silent server back; the strategy carries on by itself.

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
  A stolen key then cannot be used anywhere else, and the key does not end: one without
  an address ends after three months. Never enable withdrawals on a key. **Account
  Transfer** is a different permission: it only moves money between your own Bybit wallets,
  and the strategy needs it to take your stake out.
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
is older, and Settings > Run on my VPS shows this command with a copy button. 0.21.0 brings the
strategy and removes the older ones (the Auto, Odds, Gainers and Echo traders and the Lab). They
stop when the server is updated; the app's Strategy tab lists the positions they left open and
closes them when you say so. 0.22.0 adds the strategy's short guard and its results by month, 0.23.0 and 0.24.0 its first
learned engines and limit orders. 0.25.0 puts one better engine in their place, which trades some 250 coins every hour, and drops the paper
comparison. A strategy that is running takes that up after the update: it first downloads eight months of hourly data for a few minutes
(about 75 MB on disk), then trades much of its book once. A server older than 0.25.0 cannot take your setup over from the app.
0.26.0 lets the engine learn on from what every coin did since: update a server on 0.25.0 too, its models would only get older. A strategy that is
running goes on; the first time it makes the forecasts of the last 60 days anew, a minute or a few.
0.27.0 adds two safeguards against a total loss, both on: the hedge guard closes longs when Bybit closes shorts by force, and the emergency stop closes
everything when the strategy's money stays 40% below its high. A strategy that is running takes them up after the update.
0.28.0 says aloud when it cannot do its work, takes your stake out once its trading money has doubled (on until you switch it off), and counts what its
orders cost.
0.29.0 brings a better Max and a risk level above it, Extreme. A strategy that is running at Max takes the better one up at its next full hour, which trades a
part of the book once; Extreme only when you choose it.
0.30.0 decides four minutes before every full hour instead of a minute after it, so that its orders are there before everyone else's. A strategy that is
running does so from the next full hour on. The server's clock has to be right (`timedatectl` should say that it is synchronized): when it is late, the strategy trades after the hour, as before.
On older servers, newer charts and indicators offer the update command instead.

`git pull` updates the branch your copy was cloned from. If the server's code came from
another branch, `git pull` finds nothing new: switch to that branch once, then run the install script.
The versions from 0.21.0 on are on `claude/elegant-hawking-7t0vx0`:

```sh
cd candlewick
git remote set-branches --add origin claude/elegant-hawking-7t0vx0
git fetch origin && git checkout claude/elegant-hawking-7t0vx0
sudo sh server/install.sh
```

After that the usual command updates it. Your data, keys, pairing, port and address stay as they are.

When you stop or update the server, trading pauses and carries on when it starts
again. Your own positions keep their stop-loss and take-profit orders on Bybit
meanwhile; the strategy's positions stay open and have none. The app also says so in its notifications.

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
