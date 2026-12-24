#!/bin/sh
# server/install.sh on a made-up machine: which port and address the service gets.  sh tests/test_install.sh
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "${T:?}"' EXIT
mkdir -p "$T/src/server" "$T/src/src/server" "$T/bin" "$T/etc" "$T/usr" "$T/data"
: > "$T/src/src/server/main.cpp"

# The script with its folders moved into $T...
sed -e "s|/etc/systemd/system|$T/etc|g" -e "s|/usr/local/bin|$T/usr|g" -e "s|/var/lib/candlewick-server|$T/data|g" \
    -e "s|^MEM_MB=.*|MEM_MB=4000|" "$ROOT/server/install.sh" > "$T/src/server/install.sh"

# ...and stand-ins for what it calls.
stub() { printf '#!/bin/sh\n%s\n' "$2" > "$T/bin/$1"; chmod +x "$T/bin/$1"; }
for c in systemctl apt-get dnf useradd ufw firewall-cmd journalctl sleep; do stub "$c" 'exit 0'; done
stub id 'echo 0'
build="mkdir -p '$T/src/build-server'; echo built > '$T/src/build-server/candlewick-server'; echo '{}' > '$T/data/server.json'"
stub make "$build"
stub runuser "$build"
stub install 'from=""; to=""
for a; do from=$to; to=$a; done
case " $* " in *" -d "*) mkdir -p "$to" ;; *) cp "$from" "$to" ;; esac'

failed=0
fail() { echo "FAIL $*"; failed=$((failed + 1)); }
run() { PATH="$T/bin:$PATH" sh "$T/src/server/install.sh" "$@" > "$T/log" 2>&1; }
check() {  # what the service should be started with, then the options of this run
    want=$1
    shift
    run "$@" || { fail "install.sh $*: $(tail -n 3 "$T/log")"; return 0; }
    got=$(sed -n 's/^ExecStart=.* --port/--port/p' "$T/etc/candlewick-server.service")
    [ "$got" = "$want" ] || fail "install.sh $*: got '$got', want '$want'"
}

check "--port 8443"  # the first time
check "--port 9443" --port 9443
check "--port 9443"  # an update keeps it
grep -q "running on port 9443" "$T/log" || fail "it names another port"
check "--port 9443 --address vps.example.com" --address vps.example.com
check "--port 9443 --address vps.example.com"
check "--port 9000 --address vps.example.com" --port 9000
check "--port 9000 --address 203.0.113.7" --address 203.0.113.7
run --uninstall || fail "install.sh --uninstall"
[ ! -f "$T/etc/candlewick-server.service" ] || fail "the service is still there"
check "--port 8443"  # from the start again

echo "install.sh: 8 installs, $failed failed"
[ "$failed" -eq 0 ]
