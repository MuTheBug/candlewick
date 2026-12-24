#!/bin/sh
# Installs (or updates) candlewick-server on a Linux VPS as a service that starts
# at boot and comes back if it ever stops. Run it from the Candlewick source folder:
#
#   sudo sh server/install.sh                  install or update, then show the pairing code
#   sudo sh server/install.sh --port 9443      use another port (default 8443; an update keeps the one it has)
#   sudo sh server/install.sh --address 203.0.113.7   the address the phone should use
#   sudo sh server/install.sh --uninstall      remove the service (your data is kept)
#
# Tested on Ubuntu 22.04/24.04 and Debian 12/13; Fedora, Rocky and Alma work through dnf.
set -eu

PORT=""
ADDRESS=""
UNINSTALL=0
DATA=/var/lib/candlewick-server
BIN=/usr/local/bin/candlewick-server
UNIT=/etc/systemd/system/candlewick-server.service

while [ $# -gt 0 ]; do
    case "$1" in
        --port) PORT="${2:?--port needs a number}"; shift 2 ;;
        --address) ADDRESS="${2:?--address needs a host name or IP}"; shift 2 ;;
        --uninstall) UNINSTALL=1; shift ;;
        -h|--help) sed -n '2,11p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1 (try --help)"; exit 2 ;;
    esac
done

say() { printf '\n==> %s\n' "$*"; }
die() { printf '\nError: %s\n' "$*" >&2; exit 1; }

[ "$(id -u)" -eq 0 ] || die "run this with sudo: sudo sh server/install.sh"
command -v systemctl >/dev/null 2>&1 || die "this script needs systemd (most VPS images have it)"
# An update keeps the port and the address of the last time, or the app would lose the server.
if [ -f "$UNIT" ]; then
    [ -n "$PORT" ] || PORT=$(sed -n 's/^ExecStart=.* --port \([0-9][0-9]*\).*/\1/p' "$UNIT")
    [ -n "$ADDRESS" ] || ADDRESS=$(sed -n 's/^ExecStart=.* --address \([^ ]*\).*/\1/p' "$UNIT")
fi
[ -n "$PORT" ] || PORT=8443
case "$PORT" in ''|*[!0-9]*) die "the port must be a number" ;; esac
[ "$PORT" -ge 1 ] && [ "$PORT" -le 65535 ] || die "the port must be between 1 and 65535"

if [ "$UNINSTALL" -eq 1 ]; then
    say "Removing the service (trading pauses; your settings and keys stay in $DATA)"
    systemctl disable --now candlewick-server 2>/dev/null || true
    rm -f "$UNIT" "$BIN" /usr/local/bin/candlewick-pair
    systemctl daemon-reload
    echo "Done. To delete your data too (API keys, strategies, history): sudo rm -rf $DATA"
    exit 0
fi

SRC=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$SRC/src/server/main.cpp" ] || die "run this from the Candlewick source folder (server/install.sh inside it)"

# --- build tools and libraries ------------------------------------------------
say "Installing the build tools and libraries"
if command -v apt-get >/dev/null 2>&1; then
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -q
    apt-get install -y -q build-essential pkg-config libcurl4-openssl-dev libssl-dev zlib1g-dev ca-certificates qrencode
elif command -v dnf >/dev/null 2>&1; then
    dnf install -y gcc-c++ make pkgconf-pkg-config libcurl-devel openssl-devel zlib-devel ca-certificates
    dnf install -y qrencode 2>/dev/null || echo "(qrencode is not available here: the pairing code is shown as text only)"
else
    die "install a C++20 compiler, make, pkg-config and the libcurl, OpenSSL and zlib development files, then run this again"
fi

# --- build ---------------------------------------------------------------------
# Compiling needs about 1 GB of memory per job; small servers get a temporary swap file.
MEM_MB=$(awk '/MemTotal/ {print int($2/1024)}' /proc/meminfo)
SWAP_MB=$(awk '/SwapTotal/ {print int($2/1024)}' /proc/meminfo)
TMP_SWAP=""
if [ $((MEM_MB + SWAP_MB)) -lt 1800 ]; then
    TMP_SWAP=/candlewick-build.swap
    say "This server has ${MEM_MB} MB of memory: adding a temporary 2 GB swap file for the build"
    if ! fallocate -l 2G "$TMP_SWAP" 2>/dev/null; then dd if=/dev/zero of="$TMP_SWAP" bs=1M count=2048 status=none; fi
    chmod 600 "$TMP_SWAP"
    mkswap "$TMP_SWAP" >/dev/null
    swapon "$TMP_SWAP" || { rm -f "$TMP_SWAP"; TMP_SWAP=""; echo "(no swap possible here; building slowly with one job)"; }
fi
cleanup() { if [ -n "$TMP_SWAP" ]; then swapoff "$TMP_SWAP" 2>/dev/null || true; rm -f "$TMP_SWAP"; fi; }
trap cleanup EXIT

JOBS=$(( MEM_MB / 1100 ))
CPUS=$(nproc 2>/dev/null || echo 1)
[ "$JOBS" -ge 1 ] || JOBS=1
[ "$JOBS" -le "$CPUS" ] || JOBS=$CPUS
say "Building candlewick-server with $JOBS job(s) (a few minutes on a small server)"
BUILD_DIR="$SRC/build-server"
# Build as the folder's owner, so a later `git pull` or rebuild needs no root.
OWNER=$(stat -c %U "$SRC")
if [ "$OWNER" != root ] && command -v runuser >/dev/null 2>&1; then
    runuser -u "$OWNER" -- make -C "$SRC" -j"$JOBS" server BUILD="$BUILD_DIR" OPT=-O2
else
    make -C "$SRC" -j"$JOBS" server BUILD="$BUILD_DIR" OPT=-O2
fi
cleanup
TMP_SWAP=""

# --- the service ---------------------------------------------------------------
say "Installing the service"
if ! id candlewick >/dev/null 2>&1; then
    useradd --system --home-dir "$DATA" --no-create-home --shell /usr/sbin/nologin candlewick 2>/dev/null ||
        useradd -r -d "$DATA" -M -s /sbin/nologin candlewick
fi
install -d -o candlewick -g candlewick -m 0700 "$DATA"
WAS_RUNNING=0
systemctl is-active --quiet candlewick-server && WAS_RUNNING=1
install -m 0755 -s "$BUILD_DIR/candlewick-server" "$BIN.new"
mv -f "$BIN.new" "$BIN"

ADDRESS_ARG=""
[ -n "$ADDRESS" ] && ADDRESS_ARG=" --address $ADDRESS"
cat > "$UNIT" <<EOF
[Unit]
Description=Candlewick server (runs the Candlewick app's trading engine)
After=network-online.target time-sync.target
Wants=network-online.target

[Service]
User=candlewick
Group=candlewick
ExecStart=$BIN run --data $DATA --port $PORT$ADDRESS_ARG
# Stopping pauses trading cleanly; it carries on when the service starts again.
Restart=always
RestartSec=3
TimeoutStopSec=30
StateDirectory=candlewick-server
StateDirectoryMode=0700
UMask=0077
NoNewPrivileges=true
ProtectSystem=strict
ProtectHome=true
PrivateTmp=true
PrivateDevices=true
ProtectKernelTunables=true
ProtectKernelModules=true
ProtectControlGroups=true
RestrictSUIDSGID=true
RestrictNamespaces=true
LockPersonality=true
LimitNOFILE=4096

[Install]
WantedBy=multi-user.target
EOF

cat > /usr/local/bin/candlewick-pair <<EOF
#!/bin/sh
# Shows the code that pairs the Candlewick app with this server.
exec runuser -u candlewick -- $BIN pair --data $DATA "\$@"
EOF
chmod 0755 /usr/local/bin/candlewick-pair

systemctl daemon-reload
systemctl enable candlewick-server >/dev/null 2>&1
if [ "$WAS_RUNNING" -eq 1 ]; then
    say "Restarting with the new version (trading pauses for a moment and carries on)"
    systemctl restart candlewick-server
else
    systemctl start candlewick-server
fi

# The service makes its key and access token on its first start.
i=0
while [ ! -s "$DATA/server.json" ] && [ $i -lt 30 ]; do sleep 0.5; i=$((i + 1)); done
systemctl is-active --quiet candlewick-server ||
    die "the service did not start; see: sudo journalctl -u candlewick-server -n 50"

# --- firewall --------------------------------------------------------------------
if command -v ufw >/dev/null 2>&1 && ufw status 2>/dev/null | grep -q "Status: active"; then
    say "Opening port $PORT in the firewall (ufw)"
    ufw allow "$PORT"/tcp >/dev/null
elif command -v firewall-cmd >/dev/null 2>&1 && firewall-cmd --state >/dev/null 2>&1; then
    say "Opening port $PORT in the firewall (firewalld)"
    firewall-cmd --quiet --permanent --add-port="$PORT"/tcp && firewall-cmd --quiet --reload
fi

sleep 2
say "Candlewick server is running on port $PORT"
journalctl -u candlewick-server -n 20 --no-pager -o cat 2>/dev/null | grep "exchange check" | tail -1 || true
echo "If your VPS provider has its own firewall (a security group or list), allow TCP port $PORT there too."
if [ -n "$ADDRESS" ]; then
    /usr/local/bin/candlewick-pair --address "$ADDRESS"
else
    /usr/local/bin/candlewick-pair
fi
echo "Show this code again any time with: sudo candlewick-pair"
echo "Status: systemctl status candlewick-server    Log: sudo journalctl -u candlewick-server -f"
