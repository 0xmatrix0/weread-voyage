#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"

watch_owner=$(read_record "$STATE_DIR/owner")
event_pipe="$STATE_DIR/power.pipe"
awake_file="$STATE_DIR/pagepress.awake"
mkfifo "$event_pipe" || exit 1
lipc-wait-event -m com.lab126.powerd '*' > "$event_pipe" 2>/dev/null &
event_pid=$!
listener_identity=$(process_identity "$event_pid")
[ -n "$listener_identity" ] && write_state power_listener "$listener_identity"

# A marker is present only while the observed power state allows PagePress.
# The optional evdev path must release its grab before suspension.
notify_host() {
    if [ "$(read_record "$STATE_DIR/backend")" = gtk ] && [ -f "$STATE_DIR/host.ready" ]; then
        signal_record "$STATE_DIR/reader" USR2
    fi
}
set_awake() {
    if [ "$1" = yes ]; then
        : > "$awake_file"
    else
        rm -f "$awake_file"
    fi
    notify_host
}

finish_watcher() {
    if identity_alive "$listener_identity"; then
        kill -TERM "${listener_identity%%:*}" 2>/dev/null || :
    fi
    if [ "$(read_record "$STATE_DIR/owner")" = "$watch_owner" ]; then
        set_awake no
        rm -f "$event_pipe"
    fi
    exit 0
}
trap finish_watcher HUP TERM INT

# Open the FIFO, then read the initial state once the event subscription has
# been started. If the listener fails, EOF clears the awake marker.
exec 3< "$event_pipe"
if [ "$(bounded_read lipc-get-prop com.lab126.powerd state 2>/dev/null)" = active ]; then
    set_awake yes
else
    set_awake no
fi

first_press=0
presses=0
while IFS= read -r event <&3; do
    case "$event" in
        *goingToScreenSaver*|*readyToSuspend*) set_awake no ;;
        *outOfScreenSaver*) set_awake yes ;;
        *PowerButtonQuickPress*)
            now=$(date +%s)
            if [ "$((now - first_press))" -gt 8 ]; then
                first_press=$now
                presses=0
            fi
            presses=$((presses + 1))
            if [ "$presses" -ge 3 ]; then
                request_stop
                log "power exit requested"
                break
            fi
            ;;
    esac
done
finish_watcher
