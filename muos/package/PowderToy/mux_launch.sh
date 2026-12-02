#!/bin/sh
# HELP: The Powder Toy - falling sand sandbox. Gamepad is turned into mouse + keyboard by tptpad.

# Required by muOS: shared helpers (SETUP_APP, GET_VAR...). Do not remove.
. /opt/muos/script/var/func.sh

APP_BIN="powder"
SETUP_APP "$APP_BIN" ""

APP_DIR="$(dirname "$(readlink -f "$0")")"
DATA="$APP_DIR/data"
mkdir -p "$DATA/Saves" "$DATA/stamps"

# First run only: sane display settings for a 1280x720 screen.
# (Delete data/powder.pref to reset. Your PC powder.pref is NOT copied on purpose.)
if [ ! -f "$DATA/powder.pref" ]; then
	cat >"$DATA/powder.pref" <<'JSON'
{
	"Fullscreen" : true,
	"Resizable" : false,
	"Scale" : 1
}
JSON
fi

# Bundled libraries first. SDL2 is NOT bundled: the firmware's patched libSDL2 is used.
export LD_LIBRARY_PATH="$APP_DIR/lib:$LD_LIBRARY_PATH"

# Gamepad -> mouse/keyboard layer.
export LD_PRELOAD="$APP_DIR/lib/libtptpad.so"
# Tuning (see CONTROLS.md). Uncomment to change:
#export TPTPAD_SPEED=0.8
#export TPTPAD_FINE=0.12
#export TPTPAD_DEAD=0.12
#export TPTPAD_DEBUG=1

# CA bundle for online saves, if the firmware has one.
CAARG=""
for f in /etc/ssl/certs/ca-certificates.crt /etc/ssl/cert.pem; do
	[ -f "$f" ] && CAARG="cafile:$f" && break
done

cd "$DATA" || exit 1
# shellcheck disable=SC2086
"$APP_DIR/bin/powder" ddir "$DATA" $CAARG >"$DATA/last-run.log" 2>&1

unset LD_PRELOAD
