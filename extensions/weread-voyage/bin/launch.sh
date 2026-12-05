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

# Keep the monitors, and the optional native executable, independent of
# USB storage. Some Kindle firmware mounts its USB tree without execution.
WEREAD_RUNTIME_BIN_DIR=$(mktemp -d "$RUN_DIR/launch.XXXXXX") || exit 1
export WEREAD_RUNTIME_BIN_DIR
for script in common.sh supervisor.sh watchdog.sh power-exit.sh; do
    cp "$BIN_DIR/$script" "$WEREAD_RUNTIME_BIN_DIR/$script" || {
        discard_runtime_scripts
        exit 1
    }
done
# Quick Actions is optional; a missing helper leaves the native local
# brightness panel usable in both startup modes.
if [ -f "$BIN_DIR/quick-settings.sh" ]; then
    if ! cp "$BIN_DIR/quick-settings.sh" "$WEREAD_RUNTIME_BIN_DIR/quick-settings.sh" ||
            ! chmod 700 "$WEREAD_RUNTIME_BIN_DIR/quick-settings.sh"; then
        rm -f "$WEREAD_RUNTIME_BIN_DIR/quick-settings.sh"
    fi
fi
if [ -f "$PAGEPRESS" ]; then
    cp "$PAGEPRESS" "$WEREAD_RUNTIME_BIN_DIR/pagepress.sh" || {
        discard_runtime_scripts
        exit 1
    }
fi
if [ -f "$HOST" ]; then
    if ! cp "$HOST" "$WEREAD_RUNTIME_BIN_DIR/weread-host" ||
            ! chmod 700 "$WEREAD_RUNTIME_BIN_DIR/weread-host"; then
        rm -f "$WEREAD_RUNTIME_BIN_DIR/weread-host"
    fi
fi

WEREAD_EXTENSION_DIR=$APP_DIR
export WEREAD_EXTENSION_DIR
cd "$WEREAD_RUNTIME_BIN_DIR" || {
    discard_runtime_scripts
    exit 1
}
nohup setsid sh "$WEREAD_RUNTIME_BIN_DIR/supervisor.sh" "$mode" </dev/null >/dev/null 2>&1 &
exit 0
