#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"

case "${1:-normal}" in
    normal|no-framework) mode=${1:-normal} ;;
    *) exit 2 ;;
esac

if [ -f "$APP_DIR/uninstall.request" ]; then
    notice "WeRead: select Exit to uninstall"
    exit 1
fi

# A KUAL launcher can be killed when lab126_gui stops. A new session
# detaches the monitor before any Kindle service is changed.
if ! command -v setsid >/dev/null 2>&1 || ! command -v flock >/dev/null 2>&1; then
    notice "WeRead: launcher tools unavailable"
    send_home || :
    exit 1
fi
mkdir -p "$RUN_DIR" || exit 1
nohup setsid sh "$BIN_DIR/supervisor.sh" "$mode" </dev/null >/dev/null 2>&1 &
exit 0
