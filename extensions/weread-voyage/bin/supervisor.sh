#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"
trap 'discard_runtime_scripts' EXIT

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
    discard_session_runtime
    rm -rf "$STATE_DIR" || exit 1
fi
# If a USB marker remains after an earlier session, consume it before
# creating this session. A new reading launch should not immediately exit.
rm -f "$APP_DIR/exit.request" 2>/dev/null || exit 1
mkdir "$STATE_DIR" || exit 1
record_identity $$ "$STATE_DIR/owner" || { rmdir "$STATE_DIR"; exit 1; }
if [ -n "${WEREAD_RUNTIME_BIN_DIR:-}" ]; then
    write_state runtime_dir "$WEREAD_RUNTIME_BIN_DIR" || {
        rm -rf "$STATE_DIR"
        exit 1
    }
fi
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
# Once the watchdog is ready it owns the staged runtime files.
trap - EXIT

finish() {
    finish_status=$1
    trap '' TERM INT
    stop_requested || :
    if cleanup; then
        if [ "$finish_status" -eq 0 ]; then
            write_state launch_result closed
        else
            write_state launch_result failed
        fi
        publish_launch_status
        discard_session_runtime
        # Removing the journal is the completion signal for watchdog/exit.
        rm -rf "$STATE_DIR" || finish_status=1
    else
        write_state launch_result recovery-pending
        publish_launch_status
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
    rm -f "$STATE_DIR/host.ready" "$STATE_DIR/host.ready.stage"
    launch_phase gtk-probe
    if [ ! -x "$HOST" ]; then
        write_state fallback gtk-host-unavailable
        publish_launch_status
        return 1
    fi
    run_bounded 8 "$HOST" --probe >/dev/null 2>&1
    probe_status=$?
    write_state gtk_probe_status "$probe_status"
    if [ "$probe_status" -ne 0 ]; then
        write_state fallback gtk-probe-failed
        publish_launch_status
        return 1
    fi
    if ! mkdir -p "$DATA_DIR" || ! chmod 700 "$DATA_DIR"; then
        write_state fallback gtk-data-unavailable
        publish_launch_status
        return 1
    fi
    write_state backend gtk || return 1
    write_state input_mode "$INPUT_MODE" || return 1
    launch_phase gtk-starting
    set -- "$HOST" --run --mode "$mode" \
        --app-dir "$APP_DIR" --cookie-file "$DATA_DIR/cookies.txt" \
        --input "$HOST_INPUT" --ready-file "$STATE_DIR/host.ready" \
        --awake-file "$STATE_DIR/pagepress.awake" \
        --pagepress-preference-file "$STATE_DIR/pagepress.preference"
    if [ "$mode" = normal ] && [ -x "$BIN_DIR/quick-settings.sh" ]; then
        set -- "$@" --quick-settings-helper "$BIN_DIR/quick-settings.sh"
    fi
    if ! spawn_recorded "$STATE_DIR/reader" "$@" >/dev/null 2>&1; then
        write_state fallback gtk-spawn-failed
        publish_launch_status
        return 1
    fi
    host_pid=$spawn_pid
    remaining=$START_TIMEOUT
    while [ "$remaining" -gt 0 ] && record_alive "$STATE_DIR/reader"; do
        stop_requested && return 1
        if [ -f "$STATE_DIR/host.ready" ]; then
            log "gtk mapped"
            return 0
        fi
        sleep "$POLL_SECONDS"
        remaining=$((remaining - 1))
    done
    if ! record_alive "$STATE_DIR/reader"; then
        wait "$host_pid"
        host_status=$?
        write_state gtk_exit_status "$host_status"
        if [ "$host_status" -eq 75 ]; then
            write_state fallback user-requested-compatibility
        else
            write_state fallback gtk-start-exited
        fi
    else
        write_state fallback gtk-start-timeout
    fi
    publish_launch_status
    log "gtk startup failed"
    return 1
}

start_mesquite() {
    stop_requested && return 1
    write_state backend mesquite || return 1
    write_state input_mode native || return 1

    # Mesquite is a native framework application. If no-framework stopped
    # the GUI, restore the FSR state and framework before requesting it.
    # Never start a framework that was already stopped by another owner.
    launch_phase mesquite-framework
    if [ -f "$STATE_DIR/gui_restore" ]; then
        if ! restore_pagepress; then
            write_state mesquite_status input-restore-failed
            restore_gui || :
            return 1
        fi
        if ! restore_gui; then
            write_state mesquite_status framework-restore-failed
            return 1
        fi
        launch_phase mesquite-framework-wait
        if wait_framework_ready; then
            write_state mesquite_framework_ready confirmed
        else
            # A bounded wait prevents an early launch during normal startup;
            # if the readiness property is unavailable, let appmgr decide.
            write_state mesquite_framework_ready unconfirmed
            log "framework readiness unconfirmed"
        fi
    fi
    # Normal mode already has the framework; leave its availability check
    # to the native app manager.
    if [ "$mode" = no-framework ] && [ "$(gui_state)" != running ]; then
        write_state mesquite_status framework-unavailable
        return 1
    fi
    stop_requested && return 1

    launch_phase mesquite-preparing
    if [ ! -f "$STATE_DIR/waf_prepared" ] || ! install_waf_assets; then
        write_state mesquite_status waf-preparation-failed
        return 1
    fi
    launch_phase mesquite-registering
    if ! register_app; then
        write_state mesquite_status "${REGISTRATION_STATUS:-registry-write-failed}"
        log "app registration failed"
        return 1
    fi
    write_state mesquite_status registered
    stop_requested && return 1
    launch_phase mesquite-starting
    : > "$STATE_DIR/mesquite_launch_attempted" || return 1
    run_bounded 8 lipc-set-prop "$MGR" start "app://$APP_ID" >/dev/null 2>&1
    mesquite_start_status=$?
    write_state mesquite_start_status "$mesquite_start_status"
    if [ "$mesquite_start_status" -ne 0 ]; then
        write_state mesquite_status start-rejected
        return 1
    fi
    remaining=$START_TIMEOUT
    while [ "$remaining" -gt 0 ]; do
        stop_requested && return 1
        if reader_pid=$(find_mesquite); then
            record_identity "$reader_pid" "$STATE_DIR/reader" || return 1
            if [ "$(active_app)" = "$APP_ID" ]; then
                write_state mesquite_status ready
                log "mesquite active"
                return 0
            fi
        fi
        sleep "$POLL_SECONDS"
        remaining=$((remaining - 1))
    done
    write_state mesquite_status startup-timeout
    log "mesquite startup timed out"
    return 1
}

[ ! -f "$APP_DIR/uninstall.request" ] || finish 1
stop_requested && finish 0
if [ -f "$PAGEPRESS" ]; then
    cp "$PAGEPRESS" "$STATE_DIR/pagepress.sh" || finish 1
fi
refresh_pagepress_preference || :
log "launch mode=$mode"
memory_snapshot entry
write_state launch_mode "$mode"
write_state launch_result starting
if ! write_input_config; then
    write_state requested_input "$INPUT_MODE"
    launch_phase input-config-failed
    notice "WeRead: cannot prepare WAF"
    finish 1
fi
write_state requested_input "$INPUT_MODE"
launch_phase preparing

# Existing supervised readers focus through the session lock. An orphaned
# Mesquite instance must close before updating its fixed public docroot.
if reader_pid=$(find_mesquite); then
    write_state backend mesquite || finish 1
    record_identity "$reader_pid" "$STATE_DIR/reader" || finish 1
    stop_reader keep-power || finish 1
    rm -f "$STATE_DIR/backend" "$STATE_DIR/reader"
fi

# Stage compatibility assets in RAM only. Ordinary GTK launches must not
# write the shared app registry or public compatibility document root.
if stage_waf_assets; then
    : > "$STATE_DIR/waf_prepared"
else
    log "fallback WAF staging failed"
fi

if [ "$mode" = no-framework ]; then
    launch_phase stopping-gui
    if ! stop_gui; then
        notice "WeRead: GUI stop failed"
        finish 1
    fi
fi

stop_requested && finish 0
# Listen before mapping the GTK window so its independent pressure-key path
# starts with a known power state; this also supplies the emergency exit.
if command -v lipc-wait-event >/dev/null 2>&1; then
    spawn_recorded "$STATE_DIR/power_watcher" sh "$BIN_DIR/power-exit.sh" \
        </dev/null >/dev/null 2>&1 || :
fi

if start_gtk; then
    log "backend gtk"
else
    stop_reader keep-power || finish 1
    if [ -n "${host_pid:-}" ] && [ ! -f "$STATE_DIR/gtk_exit_status" ]; then
        wait "$host_pid"
        write_state gtk_exit_status "$?"
    fi
    rm -f "$STATE_DIR/reader" "$STATE_DIR/backend" "$STATE_DIR/host.ready"
    stop_requested && finish 0
    if ! start_mesquite; then
        stop_requested && finish 0
        notice "WeRead: reader start failed"
        finish 1
    fi
    log "backend mesquite"
fi

# Receipt of the native window's mapping/active state is the point at which
# FSR properties can be enabled without racing the old KUAL application.
enable_pagepress
memory_snapshot ready
preference_at_ready=$(read_record "$STATE_DIR/pagepress.preference")
write_state pagepress_preference_at_ready "${preference_at_ready:-unknown}"
write_state launch_result running
launch_phase ready
: > "$STATE_DIR/started"

monitor_reader() {
    while record_alive "$STATE_DIR/reader"; do
        stop_requested && finish 0
        if [ -f "$STATE_DIR/pagepress.awake" ] && ! record_alive "$STATE_DIR/power_watcher"; then
            # An abrupt loss of the event observer cannot leave the independent
            # pressure-key adapter enabled on a stale awake marker.
            rm -f "$STATE_DIR/pagepress.awake"
            signal_record "$STATE_DIR/power_listener" TERM
            if [ "$(read_record "$STATE_DIR/backend")" = gtk ]; then
                signal_record "$STATE_DIR/reader" USR2
            fi
        fi
        if [ -f "$STATE_DIR/pagepress.preference.request" ]; then
            rm -f "$STATE_DIR/pagepress.preference.request"
            refresh_pagepress_preference || :
        fi
        if [ -f "$STATE_DIR/focus_requested" ]; then
            rm -f "$STATE_DIR/focus_requested"
            refresh_pagepress_preference || :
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
    write_state gtk_exit_status "$host_status"
    log "gtk exit status=$host_status"
    if [ "$host_status" -eq 75 ] && ! stop_requested; then
        log "compatibility window requested"
        write_state fallback user-requested-compatibility
        rm -f "$STATE_DIR/reader" "$STATE_DIR/backend" "$STATE_DIR/host.ready"
        if ! start_mesquite; then
            stop_requested && finish 0
            notice "WeRead: compatibility window failed"
            finish 1
        fi
        log "backend mesquite"
        enable_pagepress
        memory_snapshot compatibility_ready
        preference_at_ready=$(read_record "$STATE_DIR/pagepress.preference")
        write_state pagepress_preference_at_ready "${preference_at_ready:-unknown}"
        launch_phase ready
        monitor_reader
    elif [ "$host_status" -ne 0 ] && ! stop_requested; then
        finish 1
    fi
fi
log "reader exited"
finish 0
