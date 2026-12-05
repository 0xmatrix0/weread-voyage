#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"
trap 'discard_runtime_scripts' EXIT

owner=${1:-}
[ -n "$owner" ] && [ "$(read_record "$STATE_DIR/owner")" = "$owner" ] || exit 1
record_identity $$ "$STATE_DIR/watchdog" || exit 1
trap '' HUP TERM INT

deadline=$(($(date +%s) + SESSION_START_TIMEOUT))
usb_deadline=0
while identity_alive "$owner"; do
    [ "$(read_record "$STATE_DIR/owner")" = "$owner" ] || exit 0
    # The USB request is also observed by the independent watchdog, so
    # it remains effective if the main supervisor is stuck in a native call.
    stop_requested || :
    if [ -f "$STATE_DIR/usb_exit_requested" ]; then
        now=$(date +%s)
        if [ "$usb_deadline" -eq 0 ]; then
            usb_deadline=$((now + 45))
            signal_record "$STATE_DIR/owner" TERM
        elif [ "$now" -ge "$usb_deadline" ]; then
            log "USB exit deadline exceeded"
            signal_record "$STATE_DIR/owner" KILL
        fi
    fi
    # This also bounds startup if an underlying service call never returns.
    if [ ! -f "$STATE_DIR/started" ] && [ "$(date +%s)" -ge "$deadline" ]; then
        log "startup deadline exceeded"
        signal_record "$STATE_DIR/owner" TERM
        sleep 2 9>&-
        signal_record "$STATE_DIR/owner" KILL
    fi
    sleep "$POLL_SECONDS" 9>&-
done
# An orderly supervisor removes its session. A still-published owner means
# its cleanup was interrupted or failed and must be retried independently.
[ "$(read_record "$STATE_DIR/owner")" = "$owner" ] || exit 0
log "watchdog recovery"
if cleanup; then
    write_state launch_result recovered
    publish_launch_status
    discard_session_runtime
    rm -rf "$STATE_DIR" && exit 0
fi
write_state launch_result recovery-pending
publish_launch_status
notice "WeRead: recover from KUAL"
exit 1
