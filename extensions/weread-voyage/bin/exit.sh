#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"

if [ "${1:-}" != "--recover-only" ] && [ -f "$APP_DIR/uninstall.request" ]; then
    exec sh "$BIN_DIR/uninstall.sh"
fi

mkdir -p "$RUN_DIR" || exit 1
exec 9> "$RUN_DIR/session.lock" || exit 1

# Ask the current owner to exit and wait for the shared lock. A surviving
# watchdog can finish recovery before an external Exit retries it.
remaining=45
while ! flock -n 9; do
    if [ -d "$STATE_DIR" ]; then
        request_stop || :
    fi
    [ "$remaining" -gt 0 ] || {
        notice "WeRead: recovery still running"
        exit 1
    }
    sleep 1 9>&-
    remaining=$((remaining - 1))
done

# Handle an existing journal left by two dead monitors and any lingering
# manually started app. A fresh Exit does not change the native GUI state.
if [ ! -d "$STATE_DIR" ]; then
    if leftover_pid=$(find_mesquite); then
        leftover_backend=mesquite
    elif leftover_pid=$(find_host); then
        leftover_backend=gtk
    else
        send_home || exit 1
        exit 0
    fi
    mkdir "$STATE_DIR" || exit 1
    write_state backend "$leftover_backend" || exit 1
    record_identity "$leftover_pid" "$STATE_DIR/reader" || :
fi

if cleanup; then
    if [ -f "$STATE_DIR/launch_mode" ]; then
        write_state launch_result recovered
        publish_launch_status
    fi
    discard_session_runtime
    rm -rf "$STATE_DIR" && exit 0
fi
notice "WeRead: recovery pending"
exit 1
