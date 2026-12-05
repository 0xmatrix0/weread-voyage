#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"

owner=${1:-}
[ -n "$owner" ] && [ "$(read_record "$STATE_DIR/owner")" = "$owner" ] || exit 1
record_identity $$ "$STATE_DIR/watchdog" || exit 1
trap '' HUP TERM INT

deadline=$(($(date +%s) + SESSION_START_TIMEOUT))
while identity_alive "$owner"; do
    [ "$(read_record "$STATE_DIR/owner")" = "$owner" ] || exit 0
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
if cleanup && rm -rf "$STATE_DIR"; then
    exit 0
fi
notice "WeRead: recover from KUAL"
exit 1
