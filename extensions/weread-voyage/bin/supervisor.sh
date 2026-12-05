#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"

# Match the stock Voyage display when KUAL omits the X11 environment.
export DISPLAY="${DISPLAY:-:0.0}"

case "${1:-}" in
    normal|no-framework) mode=$1 ;;
    *) exit 2 ;;
esac

# The lock inode stays in the private runtime directory. A watchdog inherits
# this lock, so even an unexpected supervisor death cannot permit a second
# mode to start while recovery is in progress.
exec 9> "$RUN_DIR/session.lock" || exit 1
duplicate_wait=5
while ! flock -n 9; do
    if record_alive "$STATE_DIR/owner"; then
        : > "$STATE_DIR/focus_requested"
        exit $?
    fi
    [ "$duplicate_wait" -gt 0 ] || {
        notice "WeRead: recovery in progress"
        exit 1
    }
    sleep 1 9>&-
    duplicate_wait=$((duplicate_wait - 1))
done
if [ -d "$STATE_DIR" ]; then
    # A journal can survive the simultaneous loss of supervisor and watchdog.
    if ! cleanup; then
        notice "WeRead: run recovery first"
        exit 1
    fi
    rm -rf "$STATE_DIR" || exit 1
fi
mkdir "$STATE_DIR" || exit 1
record_identity $$ "$STATE_DIR/owner" || { rmdir "$STATE_DIR"; exit 1; }
trap 'request_stop' TERM INT
trap '' HUP

# The watchdog owns recovery after an untrappable termination (SIGKILL or
# process-group loss). It runs in its own session and uses the same journal.
setsid sh "$BIN_DIR/watchdog.sh" "$(read_record "$STATE_DIR/owner")" </dev/null >/dev/null 2>&1 &
watchdog_wait=5
while ! record_alive "$STATE_DIR/watchdog"; do
    [ "$watchdog_wait" -gt 0 ] || {
        notice "WeRead: watchdog unavailable"
        rm -rf "$STATE_DIR"
        exit 1
    }
    sleep 1
    watchdog_wait=$((watchdog_wait - 1))
done

finish() {
    finish_status=$1
    trap '' TERM INT
    if cleanup; then
        # Removing the journal is the completion signal for watchdog/exit.
        rm -rf "$STATE_DIR" || finish_status=1
    else
        notice "WeRead: recovery pending"
        finish_status=1
    fi
    exit "$finish_status"
}

enable_pagepress() {
    [ -f "$STATE_DIR/pagepress.sh" ] || return 0
    if ! run_input "$STATE_DIR/pagepress.sh" enable; then
        log "input enable incomplete"
    else
        log "input initialized"
    fi
}

start_gtk() {
    [ -x "$HOST" ] || return 1
    run_bounded 8 "$HOST" --probe >/dev/null 2>&1 || return 1
    mkdir -p "$DATA_DIR" || return 1
    chmod 700 "$DATA_DIR" || return 1
    rm -f "$STATE_DIR/host.ready"
    write_state backend gtk || return 1
    "$HOST" --run --app-dir "$APP_DIR" --cookie-file "$DATA_DIR/cookies.txt" \
        --input "$HOST_INPUT" --ready-file "$STATE_DIR/host.ready" \
        --awake-file "$STATE_DIR/pagepress.awake" 9>&- >/dev/null 2>&1 &
    host_pid=$!
    if ! record_identity "$host_pid" "$STATE_DIR/reader"; then
        kill "$host_pid" 2>/dev/null || :
        return 1
    fi
    remaining=$START_TIMEOUT
    while [ "$remaining" -gt 0 ] && record_alive "$STATE_DIR/reader"; do
        [ ! -f "$STATE_DIR/exit_requested" ] || return 1
        if [ -f "$STATE_DIR/host.ready" ]; then
            log "gtk mapped"
            return 0
        fi
        sleep "$POLL_SECONDS"
        remaining=$((remaining - 1))
    done
    log "gtk startup failed"
    return 1
}

start_mesquite() {
    [ ! -f "$STATE_DIR/exit_requested" ] || return 1
    register_app || { log "app registration failed"; return 1; }
    [ ! -f "$STATE_DIR/exit_requested" ] || return 1
    write_state backend mesquite || return 1
    run_bounded 8 lipc-set-prop "$MGR" start "app://$APP_ID" >/dev/null 2>&1 || return 1
    remaining=$START_TIMEOUT
    while [ "$remaining" -gt 0 ]; do
        [ ! -f "$STATE_DIR/exit_requested" ] || return 1
        if reader_pid=$(find_mesquite); then
            record_identity "$reader_pid" "$STATE_DIR/reader" || return 1
            if [ "$(active_app)" = "$APP_ID" ]; then
                log "mesquite active"
                return 0
            fi
        fi
        sleep "$POLL_SECONDS"
        remaining=$((remaining - 1))
    done
    log "mesquite startup timed out"
    return 1
}

[ ! -f "$APP_DIR/uninstall.request" ] || finish 1
[ ! -f "$STATE_DIR/exit_requested" ] || finish 0
if [ -f "$PAGEPRESS" ]; then
    cp "$PAGEPRESS" "$STATE_DIR/pagepress.sh" || finish 1
fi
log "launch mode=$mode"
memory_snapshot entry
if ! write_input_config; then
    notice "WeRead: cannot prepare WAF"
    finish 1
fi

if [ "$mode" = no-framework ]; then
    # Register before stopping the GUI because appmgr may need its DB cache.
    # A GTK-capable device can still run even if this fallback is unavailable.
    register_app || log "fallback registration unavailable"
    if ! stop_gui; then
        notice "WeRead: GUI stop failed"
        finish 1
    fi
fi

[ ! -f "$STATE_DIR/exit_requested" ] || finish 0
# Listen before mapping the GTK window so its independent pressure-key path
# starts with a known power state; this also supplies the emergency exit.
if command -v lipc-wait-event >/dev/null 2>&1; then
    sh "$BIN_DIR/power-exit.sh" 9>&- </dev/null >/dev/null 2>&1 &
    record_identity "$!" "$STATE_DIR/power_watcher" || :
fi

# Adopt a still-running registered WAF instead of ever opening a second
# reading instance (for example after a previous manual appmgr launch).
if reader_pid=$(find_mesquite); then
    write_state backend mesquite || finish 1
    record_identity "$reader_pid" "$STATE_DIR/reader" || finish 1
    focus_reader || :
    log "backend mesquite (adopted)"
elif start_gtk; then
    log "backend gtk"
else
    stop_reader keep-power || finish 1
    rm -f "$STATE_DIR/reader" "$STATE_DIR/backend" "$STATE_DIR/host.ready"
    [ ! -f "$STATE_DIR/exit_requested" ] || finish 0
    if ! start_mesquite; then
        [ ! -f "$STATE_DIR/exit_requested" ] || finish 0
        notice "WeRead: reader start failed"
        finish 1
    fi
    log "backend mesquite"
fi

# Receipt of the native window's mapping/active state is the point at which
# FSR properties can be enabled without racing the old KUAL application.
enable_pagepress
memory_snapshot ready

: > "$STATE_DIR/started"

monitor_reader() {
    while record_alive "$STATE_DIR/reader"; do
        [ ! -f "$STATE_DIR/exit_requested" ] || finish 0
        if [ -f "$STATE_DIR/pagepress.awake" ] && ! record_alive "$STATE_DIR/power_watcher"; then
            # An abrupt loss of the event observer cannot leave the independent
            # pressure-key adapter enabled on a stale awake marker.
            rm -f "$STATE_DIR/pagepress.awake"
            signal_record "$STATE_DIR/power_listener" TERM
            if [ "$(read_record "$STATE_DIR/backend")" = gtk ]; then
                signal_record "$STATE_DIR/reader" USR2
            fi
        fi
        if [ -f "$STATE_DIR/focus_requested" ]; then
            rm -f "$STATE_DIR/focus_requested"
            focus_reader || :
            log "focus requested"
        fi
        sleep "$POLL_SECONDS"
    done
}

monitor_reader
if [ "$(read_record "$STATE_DIR/backend")" = gtk ]; then
    # The native binary is our direct child. Status 75 is reserved for the
    # user's explicit compatibility-window choice in its load-error panel.
    # Manual Exit and ordinary native exits take the existing cleanup path.
    wait "$host_pid"
    host_status=$?
    log "gtk exit status=$host_status"
    if [ "$host_status" -eq 75 ] && [ ! -f "$STATE_DIR/exit_requested" ]; then
        log "compatibility window requested"
        rm -f "$STATE_DIR/reader" "$STATE_DIR/backend" "$STATE_DIR/host.ready"
        if ! start_mesquite; then
            [ ! -f "$STATE_DIR/exit_requested" ] || finish 0
            notice "WeRead: compatibility window failed"
            finish 1
        fi
        log "backend mesquite"
        enable_pagepress
        memory_snapshot compatibility_ready
        monitor_reader
    fi
fi
log "reader exited"
finish 0
