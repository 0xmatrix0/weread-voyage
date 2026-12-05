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
initial_state=$(bounded_read lipc-get-prop com.lab126.powerd state 2>/dev/null |
    tr '[:upper:]' '[:lower:]')
if [ "$initial_state" = active ]; then
    set_awake yes
else
    set_awake no
fi

# The original PowerButtonQuickPress event is not delivered on every
# firmware. KOReader also observes goingToScreenSaver 2 (button suspend)
# and outOfScreenSaver 1 (button wake). Count those as an independent
# alternating sequence; direct and state events from the same press must
# never be combined into a single counter.
first_quick=0
quick_presses=0
first_transition=0
button_transitions=0
last_transition=

event_source() {
    printf '%s\n' "${1#*$2}" | awk '
        {
            sub(/^[[:space:]\[=:,]+/, "")
            if (match($0, /^[0-9]+/)) print substr($0, RSTART, RLENGTH)
        }
    '
}

button_transition() {
    now=$(date +%s)
    if [ "$((now - first_transition))" -gt 8 ]; then
        first_transition=$now
        button_transitions=0
        last_transition=
    fi
    if [ "$last_transition" != "$1" ]; then
        last_transition=$1
        button_transitions=$((button_transitions + 1))
    fi
    [ "$button_transitions" -ge 3 ]
}

quick_press() {
    now=$(date +%s)
    if [ "$((now - first_quick))" -gt 8 ]; then
        first_quick=$now
        quick_presses=0
    fi
    quick_presses=$((quick_presses + 1))
    [ "$quick_presses" -ge 3 ]
}

while IFS= read -r event <&3; do
    case "$event" in
        *goingToScreenSaver*)
            set_awake no
            if [ "$(event_source "$event" goingToScreenSaver)" = 2 ]; then
                if button_transition sleep; then
                    request_stop
                    log "power exit requested (button state)"
                    break
                fi
            else
                button_transitions=0
                first_transition=0
                last_transition=
            fi
            ;;
        *readyToSuspend*) set_awake no ;;
        *outOfScreenSaver*)
            # Invalidate the old state before a read-only user-preference
            # refresh; then allow mapping only on confirmed wake.
            set_awake no
            refresh_pagepress_preference || :
            set_awake yes
            if [ "$(event_source "$event" outOfScreenSaver)" = 1 ]; then
                if button_transition wake; then
                    request_stop
                    log "power exit requested (button state)"
                    break
                fi
            else
                button_transitions=0
                first_transition=0
                last_transition=
            fi
            ;;
        *PowerButtonQuickPress*)
            if quick_press; then
                request_stop
                log "power exit requested (quick press)"
                break
            fi
            ;;
    esac
done
finish_watcher
