#!/bin/sh

# Sourced by scripts after resolving BIN_DIR.
APP_DIR=$(CDPATH='' cd "$BIN_DIR/.." && pwd -P) || exit 1
APP_ID=com.github.wereadvoyage.reader
MGR=com.lab126.appmgrd
HOME_APP=com.lab126.booklet.home
RUN_DIR=${WEREAD_RUN_DIR:-/var/run/weread-voyage}
STATE_DIR=$RUN_DIR/session
DATA_DIR=${WEREAD_DATA_DIR:-/var/local/weread-voyage}
APPREG=${WEREAD_APPREG:-/var/local/appreg.db}
MESQUITE=${WEREAD_MESQUITE:-/usr/bin/mesquite}
PROC_DIR=${WEREAD_PROC_DIR:-/proc}
HOST=$APP_DIR/native/weread-host
PAGEPRESS=$APP_DIR/input/pagepress.sh
START_TIMEOUT=${WEREAD_START_TIMEOUT:-30}
POLL_SECONDS=${WEREAD_POLL_SECONDS:-1}
SESSION_START_TIMEOUT=${WEREAD_SESSION_START_TIMEOUT:-120}

umask 077

# Older Kindle BusyBox releases take -t SECS; newer systems use a
# positional duration. Detect the installed utility rather than assuming.
TIMEOUT_STYLE=
if command -v timeout >/dev/null 2>&1; then
    case "$(timeout --help 2>&1)" in
        *'-t SECS'*) TIMEOUT_STYLE=legacy ;;
        *) TIMEOUT_STYLE=positional ;;
    esac
fi

bounded_read() {
    case "$TIMEOUT_STYLE" in
        legacy) timeout -s KILL -t 5 "$@" 9>&- ;;
        positional) timeout -s KILL 5 "$@" 9>&- ;;
        *) "$@" 9>&- ;;
    esac
}

# Diagnostics contain only fixed labels, numeric status and memory counters.
log() {
    [ -f "$APP_DIR/diagnostics.enable" ] || return 0
    printf '%s %s\n' "$(date '+%Y-%m-%d %H:%M:%S')" "$*" >> "$APP_DIR/diagnostics.log"
}

memory_snapshot() {
    [ -f "$APP_DIR/diagnostics.enable" ] || return 0
    if [ -r "$PROC_DIR/meminfo" ]; then
        log "memory $1 $(awk '/^(MemFree|MemAvailable|Buffers|Cached):/ { printf "%s=%s ", $1, $2 }' "$PROC_DIR/meminfo")"
    fi
}

notice() {
    log "$1"
    if command -v eips >/dev/null 2>&1; then
        eips 0 0 "$1" >/dev/null 2>&1 || :
    fi
}

# Start time distinguishes a live process from a recycled PID. Zombies have
# already exited. The fallback is useful when running host-side shell checks.
process_identity() {
    case $1 in ''|*[!0-9]*|0|1) return 1 ;; esac
    kill -0 "$1" 2>/dev/null || return 1
    if [ -r "$PROC_DIR/$1/stat" ]; then
        proc_stat=$(cat "$PROC_DIR/$1/stat" 2>/dev/null) || return 1
        proc_fields=${proc_stat##*) }
        proc_started=$(printf '%s\n' "$proc_fields" | awk '$1 != "Z" { print $20 }')
        [ -n "$proc_started" ] || return 1
    else
        proc_started=$(ps -o lstart= -p "$1" 2>/dev/null) || return 1
        [ -n "$proc_started" ] || return 1
    fi
    printf '%s:%s\n' "$1" "$proc_started"
}

identity_alive() {
    [ -n "$1" ] && [ "$(process_identity "${1%%:*}")" = "$1" ]
}

record_identity() {
    process_identity "$1" > "$2.new" || { rm -f "$2.new"; return 1; }
    mv -f "$2.new" "$2"
}

read_record() {
    [ -r "$1" ] && cat "$1"
}

record_alive() {
    identity_alive "$(read_record "$1")"
}

signal_record() {
    target_record=$(read_record "$1")
    identity_alive "$target_record" || return 0
    kill "-$2" "${target_record%%:*}" 2>/dev/null || :
}

write_state() {
    printf '%s\n' "$2" > "$STATE_DIR/$1.new" &&
        mv -f "$STATE_DIR/$1.new" "$STATE_DIR/$1"
}

# Do not accept socket/DB errors or ambiguous strings as a GUI state.
gui_state() {
    gui_status=$(bounded_read status lab126_gui 2>/dev/null)
    case "$gui_status" in
        'lab126_gui start/running'*) printf '%s\n' running ;;
        'lab126_gui stop/waiting'*) printf '%s\n' stopped ;;
        *) return 1 ;;
    esac
}

wait_gui() {
    gui_limit=15
    while [ "$gui_limit" -gt 0 ]; do
        [ "$(gui_state)" = "$1" ] && return 0
        sleep 1
        gui_limit=$((gui_limit - 1))
    done
    return 1
}

# The GUI-control commands and native backend probe must never leave recovery
# waiting forever. Keep their actual process identity in the session journal.
run_bounded() {
    command_limit=$1
    shift
    "$@" 9>&- &
    command_pid=$!
    if ! record_identity "$command_pid" "$STATE_DIR/operation"; then
        wait "$command_pid"
        command_status=$?
        rm -f "$STATE_DIR/operation"
        return "$command_status"
    fi
    while record_alive "$STATE_DIR/operation" && [ "$command_limit" -gt 0 ]; do
        sleep 1
        command_limit=$((command_limit - 1))
    done
    if record_alive "$STATE_DIR/operation"; then
        signal_record "$STATE_DIR/operation" TERM
        sleep 1
        signal_record "$STATE_DIR/operation" KILL
    fi
    wait "$command_pid"
    command_status=$?
    rm -f "$STATE_DIR/operation"
    return "$command_status"
}

stop_gui() {
    case "$(gui_state)" in
        running)
            # Journal prior state before changing it. Even if stop fails,
            # recovery can check the actual state and start only if needed.
            write_state gui_restore pending || return 1
            run_bounded 12 stop lab126_gui >/dev/null 2>&1 || return 1
            wait_gui stopped || return 1
            log "gui stopped"
            ;;
        stopped) log "gui already stopped" ;;
        *) log "gui state unavailable"; return 1 ;;
    esac
}

restore_gui() {
    [ -f "$STATE_DIR/gui_restore" ] || return 0
    if [ "$(gui_state)" != running ]; then
        # If the interrupted stop is still in progress, allow Upstart to
        # settle before the start request.
        if [ "$(gui_state)" != stopped ]; then
            wait_gui stopped || :
        fi
        run_bounded 12 start lab126_gui >/dev/null 2>&1 || :
        wait_gui running || { log "gui restore failed"; return 1; }
    fi
    rm -f "$STATE_DIR/gui_restore"
    log "gui restored"
}

send_home() {
    if [ -d "$STATE_DIR" ]; then
        run_bounded 5 lipc-set-prop "$MGR" start "app://$HOME_APP" >/dev/null 2>&1
    else
        bounded_read lipc-set-prop "$MGR" start "app://$HOME_APP" >/dev/null 2>&1
    fi
}

# SQL values are fixed except the installed WAF directory. The registered
# command accepts a conventional USB extension path without metacharacters.
register_app() {
    case "$APP_DIR:$MESQUITE" in *[!a-zA-Z0-9_./:-]*) return 1 ;; esac
    [ -f "$APPREG" ] || return 1
    [ -f "$APP_DIR/waf/config.xml" ] || return 1
    sqlite3 "$APPREG" >/dev/null <<SQL
.bail on
.timeout 5000
BEGIN IMMEDIATE;
INSERT INTO handlerIds(handlerId)
  SELECT '$APP_ID' WHERE NOT EXISTS (
    SELECT 1 FROM handlerIds WHERE handlerId = '$APP_ID'
  );
DELETE FROM properties WHERE handlerId = '$APP_ID'
  AND name IN ('command', 'unloadPolicy', 'whisper-touch');
INSERT INTO properties(handlerId, name, value)
  VALUES ('$APP_ID', 'command', '$MESQUITE -l $APP_ID -c $APP_DIR/waf/');
INSERT INTO properties(handlerId, name, value)
  VALUES ('$APP_ID', 'unloadPolicy', 'unloadOnPause');
INSERT INTO properties(handlerId, name, value)
  VALUES ('$APP_ID', 'whisper-touch', 'supported');
COMMIT;
SQL
}

unregister_app() {
    [ -f "$APPREG" ] || return 0
    sqlite3 "$APPREG" >/dev/null <<SQL
.bail on
.timeout 5000
BEGIN IMMEDIATE;
DELETE FROM properties WHERE handlerId = '$APP_ID';
DELETE FROM handlerIds WHERE handlerId = '$APP_ID';
COMMIT;
SQL
}

active_app() {
    bounded_read lipc-get-prop "$MGR" activeApp 2>/dev/null
}

# Require the exact launch ID as a separate argument, and an actual Mesquite
# executable name. Never terminate generic browser/mesquite processes.
is_our_mesquite() {
    case $1 in ''|*[!0-9]*) return 1 ;; esac
    [ -r "$PROC_DIR/$1/cmdline" ] || return 1
    tr '\000' '\n' < "$PROC_DIR/$1/cmdline" | awk -v id="$APP_ID" '
        NR == 1 { executable = $0 }
        previous == "-l" && $0 == id { wanted = 1 }
        { previous = $0 }
        END { exit !(wanted && executable ~ /(^|\/)mesquite$/) }
    '
}

find_mesquite() {
    if [ "$(active_app)" = "$APP_ID" ]; then
        app_pid=$(bounded_read lipc-get-prop "$MGR" activeAppPid 2>/dev/null)
        if is_our_mesquite "$app_pid" && process_identity "$app_pid" >/dev/null; then
            printf '%s\n' "$app_pid"
            return 0
        fi
    fi
    for app_pid in $(pidof mesquite 2>/dev/null); do
        if is_our_mesquite "$app_pid" && process_identity "$app_pid" >/dev/null; then
            printf '%s\n' "$app_pid"
            return 0
        fi
    done
    return 1
}

find_host() {
    for app_pid in $(pidof weread-host 2>/dev/null); do
        [ -r "$PROC_DIR/$app_pid/cmdline" ] || continue
        if tr '\000' '\n' < "$PROC_DIR/$app_pid/cmdline" | awk -v app="$APP_DIR" '
            NR == 1 { executable = $0 }
            previous == "--app-dir" && $0 == app { wanted = 1 }
            { previous = $0 }
            END { exit !(wanted && executable ~ /(^|\/)weread-host$/) }
        ' && process_identity "$app_pid" >/dev/null; then
            printf '%s\n' "$app_pid"
            return 0
        fi
    done
    return 1
}

write_input_config() {
    INPUT_MODE=native
    if [ -f "$APP_DIR/pagepress.mode" ]; then
        case "$(cat "$APP_DIR/pagepress.mode")" in
            mapped) INPUT_MODE=mapped ;;
            native) ;;
            *) log "invalid input mode; using native" ;;
        esac
    fi
    case "$INPUT_MODE" in
        mapped) HOST_INPUT=adapter ;;
        *) HOST_INPUT=system ;;
    esac
    printf "window.WereadVoyageConfig = { pagePressMode: '%s' };\n" "$INPUT_MODE" > "$APP_DIR/waf/runtime-config.js.new" &&
        mv -f "$APP_DIR/waf/runtime-config.js.new" "$APP_DIR/waf/runtime-config.js"
}

request_stop() {
    : > "$STATE_DIR/exit_requested"
}

run_input() {
    input_helper=$1
    input_action=$2
    if [ -f "$APP_DIR/diagnostics.enable" ]; then
        # pagepress.sh reports only the device path, named driver properties
        # and numeric settings. The host's web-content output is discarded.
        run_bounded 15 sh "$input_helper" "$input_action" "$STATE_DIR" >/dev/null 2>> "$APP_DIR/diagnostics.log"
    else
        run_bounded 15 sh "$input_helper" "$input_action" "$STATE_DIR" >/dev/null 2>&1
    fi
}

stop_power_listener() {
    signal_record "$STATE_DIR/power_watcher" TERM
    signal_record "$STATE_DIR/power_listener" TERM
    power_limit=3
    while [ "$power_limit" -gt 0 ]; do
        if ! record_alive "$STATE_DIR/power_watcher" &&
                ! record_alive "$STATE_DIR/power_listener"; then
            return 0
        fi
        sleep 1
        power_limit=$((power_limit - 1))
    done
    signal_record "$STATE_DIR/power_watcher" KILL
    signal_record "$STATE_DIR/power_listener" KILL
}

stop_reader() {
    backend=$(read_record "$STATE_DIR/backend")
    if [ "${1:-}" != keep-power ]; then
        stop_power_listener
    fi
    if record_alive "$STATE_DIR/operation"; then
        signal_record "$STATE_DIR/operation" TERM
        sleep 1
        signal_record "$STATE_DIR/operation" KILL
    fi
    rm -f "$STATE_DIR/operation"
    if [ "$backend" = mesquite ]; then
        run_bounded 5 lipc-set-prop "$MGR" stop "$APP_ID" >/dev/null 2>&1 || :
        if ! record_alive "$STATE_DIR/reader"; then
            leftover_pid=$(find_mesquite) &&
                record_identity "$leftover_pid" "$STATE_DIR/reader"
        fi
    elif [ "$backend" = gtk ]; then
        if ! record_alive "$STATE_DIR/reader"; then
            leftover_pid=$(find_host) &&
                record_identity "$leftover_pid" "$STATE_DIR/reader"
        fi
        signal_record "$STATE_DIR/reader" TERM
    fi
    stop_limit=5
    while record_alive "$STATE_DIR/reader" && [ "$stop_limit" -gt 0 ]; do
        sleep 1
        stop_limit=$((stop_limit - 1))
    done
    if record_alive "$STATE_DIR/reader"; then
        signal_record "$STATE_DIR/reader" TERM
        sleep 1
    fi
    if record_alive "$STATE_DIR/reader"; then
        signal_record "$STATE_DIR/reader" KILL
        sleep 1
    fi
    ! record_alive "$STATE_DIR/reader"
}

# Cleanup is idempotent so a separate watchdog can repeat interrupted work.
cleanup() {
    rc=0
    log "cleanup begin"
    stop_reader || { log "reader stop failed"; rc=1; }
    if [ -f "$STATE_DIR/pagepress.sh" ]; then
        run_input "$STATE_DIR/pagepress.sh" restore ||
            { log "input restore failed"; rc=1; }
    elif [ -d "$STATE_DIR/pagepress-fsr" ]; then
        if [ ! -f "$PAGEPRESS" ] ||
                ! run_input "$PAGEPRESS" restore; then
            log "input restore helper unavailable or failed"
            rc=1
        fi
    fi
    restore_gui || rc=1
    # The restored GUI may still be bringing its native LIPC service up.
    home_limit=5
    while [ "$home_limit" -gt 0 ]; do
        if send_home; then
            break
        fi
        sleep 1
        home_limit=$((home_limit - 1))
    done
    [ "$home_limit" -gt 0 ] || { log "home request unavailable"; rc=1; }
    memory_snapshot exit
    log "cleanup end status=$rc"
    return "$rc"
}

focus_reader() {
    case "$(read_record "$STATE_DIR/backend")" in
        gtk) signal_record "$STATE_DIR/reader" USR1 ;;
        mesquite) run_bounded 5 lipc-set-prop "$MGR" start "app://$APP_ID" >/dev/null 2>&1 ;;
    esac
}
