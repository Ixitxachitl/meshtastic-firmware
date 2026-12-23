#!/usr/bin/env bash
# Builds meshtasticd for the M5Stack CardputerZero and packages it as an APPLaunch app.
# Run on arm64 Debian 13 (or an arm64 debian:trixie container).
set -euo pipefail
cd "$(dirname "$0")/.."

PIO_ENV=native-cardputer-zero
SRC=packaging/cardputer-zero
ARCH=$(dpkg --print-architecture)

if [[ $ARCH != arm64 ]]; then
	echo "The CardputerZero needs an arm64 build, but this machine is $ARCH." >&2
	exit 1
fi
for tool in pio rsvg-convert dpkg-shlibdeps curl; do
	command -v "$tool" >/dev/null || {
		echo "Missing $tool (needs platformio, librsvg2-bin, dpkg-dev and curl)." >&2
		exit 1
	}
done

pio run -e "$PIO_ENV"

# Dated, so apt sees each build as newer than the last
VERSION=$(bin/buildinfo.py short).git$(TZ=UTC git log -1 --date=format-local:%Y%m%d%H%M%S --format=%cd).$(git rev-parse --short=7 HEAD)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
ROOT=$WORK/root
APPLAUNCH=$ROOT/usr/share/APPLaunch

install -Dm755 -s ".pio/build/$PIO_ENV/meshtasticd" "$ROOT/usr/lib/meshtastic-app/meshtasticd"
install -Dm644 "$SRC/config.yaml" "$ROOT/etc/meshtastic-app/config.yaml"
install -Dm755 "$SRC/meshtastic-app" "$APPLAUNCH/bin/meshtastic-app"
install -Dm644 "$SRC/meshtastic.desktop" "$APPLAUNCH/applications/meshtastic.desktop"
install -d "$APPLAUNCH/share/images"
rsvg-convert -w 128 -h 128 bin/org.meshtastic.meshtasticd.svg -o "$APPLAUNCH/share/images/meshtastic.png"

WEB=$ROOT/usr/share/meshtastic-app/web
install -d "$WEB"
fetch() { curl -fsSL --retry 5 --retry-all-errors "$1" -o "$2"; }
WEB_TAG=v$(cat bin/web.version)
fetch "https://github.com/meshtastic/web/releases/download/$WEB_TAG/build.tar" "$WORK/web.tar"
tar -xf "$WORK/web.tar" -C "$WEB" --no-same-owner
gunzip -r "$WEB"

# The client's release leaves out the SQLite file it stores messages with.
WASM=$(grep -rhoE 'sqlite3-[A-Za-z0-9_-]+\.wasm' "$WEB" | sort -u)
if [[ -n $WASM && ! -e $WEB/$WASM ]]; then
	fetch "https://raw.githubusercontent.com/meshtastic/web/$WEB_TAG/pnpm-lock.yaml" "$WORK/pnpm-lock.yaml"
	SQLITE=$(sed -n "s/^  '@sqlite.org\/sqlite-wasm@\([^'(]*\)':.*/\1/p" "$WORK/pnpm-lock.yaml" | sort -u)
	fetch "https://registry.npmjs.org/@sqlite.org/sqlite-wasm/-/sqlite-wasm-$SQLITE.tgz" "$WORK/sqlite.tgz"
	tar -xOzf "$WORK/sqlite.tgz" package/dist/sqlite3.wasm >"$WEB/$WASM"
	chmod 644 "$WEB/$WASM"
fi

bin/patch-cardputer-zero-web.py "$WEB" "$SRC/web-connect.js"

# dpkg-shlibdeps insists on a source package layout.
mkdir "$WORK/debian"
printf 'Source: meshtastic-app\n\nPackage: meshtastic-app\nArchitecture: arm64\n' >"$WORK/debian/control"
DEPENDS=$(cd "$WORK" && dpkg-shlibdeps -O root/usr/lib/meshtastic-app/meshtasticd | sed -n 's/^shlibs:Depends=//p')

install -d "$ROOT/DEBIAN"
echo /etc/meshtastic-app/config.yaml >"$ROOT/DEBIAN/conffiles"
cat >"$ROOT/DEBIAN/control" <<EOF
Package: meshtastic-app
Version: $VERSION
Architecture: arm64
Section: APPLaunch
Priority: optional
Maintainer: Meshtastic <noreply@meshtastic.org>
Depends: ${DEPENDS:+$DEPENDS, }ca-certificates, python3, util-linux
Recommends: avahi-daemon
Description: Meshtastic node for the M5Stack CardputerZero
 Runs a Meshtastic node with its colour interface on the built-in screen,
 using the Cap LoRa-1262. Started from the CardputerZero launcher.
EOF

mkdir -p release
OUT=release/meshtastic-app_${VERSION}-rev1_arm64.deb
dpkg-deb --root-owner-group --build "$ROOT" "$OUT"
echo "Built $OUT"
