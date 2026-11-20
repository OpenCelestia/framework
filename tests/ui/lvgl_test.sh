#!/bin/sh

# LVGL test helper script.
# Run from generated test directory (e.g. /mnt/nfs/framework).

set -eu

export TSLIB_CONFFILE=/etc/config/ts.rgb.conf
export TSLIB_CALIBFILE=/etc/config/ts_calibrate.rgb.conf
export TSLIB_PLUGINDIR=/usr/bin/tslib/lib/ts
export TSLIB_TSDEVICE=/dev/input/event1
export TSLIB_CONSOLEDEVICE=none
export LD_LIBRARY_PATH="${LD_LIBRARY_PATH:-}:/usr/bin/tslib/lib:/lib:/usr/lib"

CMD="${1:-smoke}"
DURATION="${2:-10}"

BIN=""
for p in \
    "./lv_port_test" \
    "/mnt/nfs/framework/lv_port_test" \
    "/framework/lv_port_test"
do
    if [ -x "$p" ]; then
        BIN="$p"
        break
    fi
done

if [ -z "$BIN" ]; then
    echo "[lvgl_test] ERROR: lv_port_test not found." >&2
    echo "[lvgl_test] expected in current directory or /mnt/nfs/framework." >&2
    exit 1
fi

echo "[lvgl_test] BIN=$BIN CMD=$CMD DURATION=$DURATION"
echo "[lvgl_test] TSLIB_CONFFILE=$TSLIB_CONFFILE"
echo "[lvgl_test] TSLIB_PLUGINDIR=$TSLIB_PLUGINDIR"
echo "[lvgl_test] TSLIB_TSDEVICE=$TSLIB_TSDEVICE"

case "$CMD" in
    diag|smoke)
        exec "$BIN" "$CMD"
        ;;
    run)
        exec "$BIN" run "$DURATION"
        ;;
    *)
        echo "[lvgl_test] Usage: $0 {diag|smoke|run} [duration]" >&2
        exit 2
        ;;
esac

