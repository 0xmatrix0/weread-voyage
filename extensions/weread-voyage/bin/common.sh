#!/bin/sh

# Sourced by scripts after resolving BIN_DIR.
if [ -n "${WEREAD_EXTENSION_DIR:-}" ]; then
    APP_DIR=$WEREAD_EXTENSION_DIR
else
    APP_DIR=$(CDPATH='' cd "$BIN_DIR/.." && pwd -P) || exit 1
fi
APP_ID=com.github.wereadvoyage.reader
MGR=com.lab126.appmgrd
HOME_APP=com.lab126.booklet.home
RUN_DIR=${WEREAD_RUN_DIR:-/var/run/weread-voyage}
STATE_DIR=$RUN_DIR/session
DATA_DIR=${WEREAD_DATA_DIR:-/var/local/weread-voyage}
APPREG=${WEREAD_APPREG:-/var/local/appreg.db}
# Keep public WAF resources separate from the engine's app-specific store
# and from the private GTK data directory.
WAF_DIR=${WEREAD_WAF_DIR:-/var/local/weread-voyage-ui/$APP_ID}
WAF_PARENT=${WAF_DIR%/*}
WAF_FILES='config.xml index.html header.html error.html shell.css shell.js native-controls.js native-header.js runtime-config.js'
MESQUITE=${WEREAD_MESQUITE:-/usr/bin/mesquite}
PROC_DIR=${WEREAD_PROC_DIR:-/proc}
HOST=$APP_DIR/native/weread-host
PAGEPRESS=$APP_DIR/input/pagepress.sh
if [ -n "${WEREAD_RUNTIME_BIN_DIR:-}" ]; then
    HOST=$WEREAD_RUNTIME_BIN_DIR/weread-host
    PAGEPRESS=$WEREAD_RUNTIME_BIN_DIR/pagepress.sh
fi
START_TIMEOUT=${WEREAD_START_TIMEOUT:-30}
POLL_SECONDS=${WEREAD_POLL_SECONDS:-1}
SESSION_START_TIMEOUT=${WEREAD_SESSION_START_TIMEOUT:-120}
FRAMEWORK_TIMEOUT=${WEREAD_FRAMEWORK_TIMEOUT:-20}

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

# A detached supervisor and watchdog use their own files on the private
# runtime filesystem while the Kindle exports and remounts USB storage.
discard_runtime_scripts() {
    discard_path=${1:-${WEREAD_RUNTIME_BIN_DIR:-}}
    case "$discard_path" in
        "$RUN_DIR"/launch.*) ;;
        *) return 0 ;;
    esac
    discard_name=${discard_path##*/}
    case "$discard_name" in
        launch.[a-zA-Z0-9][a-zA-Z0-9][a-zA-Z0-9][a-zA-Z0-9][a-zA-Z0-9][a-zA-Z0-9]) ;;
        *) return 1 ;;
    esac
    [ "$discard_path" = "$RUN_DIR/$discard_name" ] || return 1
    [ ! -L "$discard_path" ] || return 1
    [ -e "$discard_path" ] || return 0
    [ -d "$discard_path" ] || return 1
    (
        CDPATH='' cd "$discard_path" || exit 1
        discard_real=$(pwd -P) || exit 1
        runtime_real=$(CDPATH='' cd "$RUN_DIR" && pwd -P) || exit 1
        [ "$discard_real" = "$runtime_real/$discard_name" ] || exit 1
        # Remove only the launcher files we staged, never unknown content.
        rm -f common.sh supervisor.sh watchdog.sh power-exit.sh quick-settings.sh pagepress.sh weread-host
    ) || return 1
    rmdir "$discard_path" 2>/dev/null || :
}

discard_session_runtime() {
    session_runtime=$(read_record "$STATE_DIR/runtime_dir")
    [ -n "$session_runtime" ] || return 0
    discard_runtime_scripts "$session_runtime" || log "session runtime cleanup skipped"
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

# A small always-on, non-sensitive snapshot for the most recent launch.
# Only publish on backend/lifecycle transitions; detailed diagnostics stay opt-in.
publish_launch_status() {
    [ -f "$STATE_DIR/launch_mode" ] || return 0
    [ -d "$APP_DIR" ] || return 0
    {
        for field in launch_mode backend requested_input input_mode launch_phase fallback \
                pagepress_preference_at_ready gtk_probe_status gtk_exit_status gtk_start_stage \
                mesquite_status mesquite_start_status mesquite_framework_ready launch_result; do
            case "$field" in
                gtk_start_stage) value=$(read_record "$STATE_DIR/host.ready.stage") ;;
                *) value=$(read_record "$STATE_DIR/$field") ;;
            esac
            case "$value" in *[!a-zA-Z0-9_-]*) value=unavailable ;; esac
            printf '%s=%s\n' "$field" "${value:-none}"
        done
        if [ -f "$STATE_DIR/usb_exit_requested" ]; then
            printf 'exit_source=usb\n'
        fi
    } > "$APP_DIR/last-launch.txt.new" 2>/dev/null &&
        mv -f "$APP_DIR/last-launch.txt.new" "$APP_DIR/last-launch.txt" 2>/dev/null
    return 0
}

launch_phase() {
    write_state launch_phase "$1"
    publish_launch_status
}

# Do not accept socket/DB errors or ambiguous strings as a job state.
job_state() {
    job_status=$(bounded_read status "$1" 2>/dev/null)
    case "$job_status" in
        "$1 start/running"*) printf '%s\n' running ;;
        "$1 stop/waiting"*) printf '%s\n' stopped ;;
        *) return 1 ;;
    esac
}

gui_state() {
    job_state lab126_gui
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

# Stock libappmgr's has_framework_started checks this exact KAF property.
# The parent Upstart job can be running before the native framework is ready.
wait_framework_ready() {
    framework_deadline=$(($(date +%s) + FRAMEWORK_TIMEOUT))
    while :; do
        if [ "$(gui_state)" = running ] &&
                [ "$(bounded_read lipc-get-prop -i com.lab126.kaf frameworkStarted 2>/dev/null)" = 1 ]; then
            return 0
        fi
        [ "$(date +%s)" -lt "$framework_deadline" ] || return 1
        sleep "$POLL_SECONDS"
    done
}

# Give the child permission to exec only after its exact process identity
# is durable in the session journal. If the owner dies in between fork and
# publication, the waiting child exits without changing the device state.
spawn_recorded() {
    spawn_record=$1
    shift
    spawn_owner=$(process_identity $$) || return 1
    spawn_counter=$((${spawn_counter:-0} + 1))
    spawn_gate="$STATE_DIR/child.$$.$spawn_counter.go"
    (
        while [ ! -f "$spawn_gate" ]; do
            identity_alive "$spawn_owner" || exit 125
            sleep "$POLL_SECONDS"
        done
        identity_alive "$spawn_owner" || exit 125
        rm -f "$spawn_gate"
        exec "$@"
    ) 9>&- &
    spawn_pid=$!
    if ! record_identity "$spawn_pid" "$spawn_record" || ! : > "$spawn_gate"; then
        kill "$spawn_pid" 2>/dev/null || :
        wait "$spawn_pid" 2>/dev/null || :
        rm -f "$spawn_gate"
        return 1
    fi
}

# The GUI-control commands and native backend probe must never leave recovery
# waiting forever. Keep their actual process identity in the session journal.
run_bounded() {
    command_limit=$1
    shift
    spawn_recorded "$STATE_DIR/operation" "$@" || return 1
    command_pid=$spawn_pid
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
    # Re-check a running state after the stop child has been cancelled,
    # allowing an already-accepted Upstart transition to become visible.
    if [ "$(gui_state)" = running ]; then
        sleep 1
    fi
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
    [ "$(active_app)" != "$HOME_APP" ] || return 0
    if [ -d "$STATE_DIR" ]; then
        run_bounded 5 lipc-set-prop "$MGR" start "app://$HOME_APP" >/dev/null 2>&1
    else
        bounded_read lipc-set-prop "$MGR" start "app://$HOME_APP" >/dev/null 2>&1
    fi
}

# Require both application-owned path components. The stock /var/local
# ancestor may be a system symlink, but neither of our directories may be.
waf_parent_valid() {
    case "$WAF_DIR" in "$WAF_PARENT/$APP_ID") ;; *) return 1 ;; esac
    case "$WAF_PARENT" in /*/weread-voyage-ui) ;; *) return 1 ;; esac
    [ ! -L "$WAF_PARENT" ] || return 1
    [ -d "$WAF_PARENT" ] || return 1
    waf_parent_real=$(CDPATH='' cd "$WAF_PARENT" && pwd -P) || return 1
    waf_ancestor_real=$(CDPATH='' cd "${WAF_PARENT%/*}" && pwd -P) || return 1
    [ "$waf_parent_real" = "$waf_ancestor_real/weread-voyage-ui" ]
}

waf_directory_valid() {
    waf_parent_valid || return 1
    [ ! -L "$WAF_DIR" ] || return 1
    [ -d "$WAF_DIR" ] || return 1
    waf_physical=$(CDPATH='' cd "$WAF_DIR" && pwd -P) || return 1
    [ "$waf_physical" = "$waf_parent_real/$APP_ID" ]
}

stage_waf_assets() {
    # Keep compatibility resources available even if the USB tree is later
    # exported, without touching the persistent registry or WAF docroot.
    [ -d "$APP_DIR/waf" ] && [ ! -L "$APP_DIR/waf" ] || return 1
    waf_stage="$STATE_DIR/waf-assets"
    mkdir -p "$waf_stage" || return 1
    for waf_file in $WAF_FILES; do
        if [ "$waf_file" = runtime-config.js ]; then
            printf "window.WereadVoyageConfig = { pagePressMode: 'native' };\n" > "$waf_stage/$waf_file" || return 1
        else
            [ -f "$APP_DIR/waf/$waf_file" ] && [ ! -L "$APP_DIR/waf/$waf_file" ] || return 1
            cp "$APP_DIR/waf/$waf_file" "$waf_stage/$waf_file" || return 1
        fi
        chmod 644 "$waf_stage/$waf_file" || return 1
    done
}

install_waf_assets() {
    case "$WAF_DIR" in "$WAF_PARENT/$APP_ID") ;; *) return 1 ;; esac
    case "$WAF_PARENT" in /*/weread-voyage-ui) ;; *) return 1 ;; esac
    [ ! -L "$WAF_PARENT" ] && [ ! -L "$WAF_DIR" ] || return 1
    [ -d "${WAF_PARENT%/*}" ] || return 1
    if [ ! -e "$WAF_PARENT" ]; then
        mkdir -m 755 "$WAF_PARENT" || return 1
    fi
    waf_parent_valid || return 1
    if [ ! -e "$WAF_DIR" ]; then
        mkdir -m 755 "$WAF_DIR" || return 1
    fi
    waf_directory_valid || return 1

    waf_stage="$STATE_DIR/waf-assets"
    [ -d "$waf_stage" ] || return 1
    (
        CDPATH='' cd "$WAF_DIR" || exit 1
        [ "$(pwd -P)" = "$waf_physical" ] || exit 1
        for waf_file in $WAF_FILES; do
            [ -f "$waf_stage/$waf_file" ] && [ ! -L "$waf_stage/$waf_file" ] || exit 1
            [ ! -L "$waf_file" ] || exit 1
            if [ -e "$waf_file" ] && [ ! -f "$waf_file" ]; then exit 1; fi
            # Reserved temp names can be retried after interruption.
            waf_pending=".weread-$waf_file.new"
            rm -f "$waf_pending" || exit 1
            if [ -f "$waf_file" ] && cmp -s "$waf_stage/$waf_file" "$waf_file"; then
                continue
            fi
            if ! cp "$waf_stage/$waf_file" "$waf_pending" ||
                    ! chmod 644 "$waf_pending" || ! mv -f "$waf_pending" "$waf_file"; then
                rm -f "$waf_pending"
                exit 1
            fi
        done
    )
}

remove_waf() {
    case "$WAF_DIR" in "$WAF_PARENT/$APP_ID") ;; *) return 1 ;; esac
    case "$WAF_PARENT" in /*/weread-voyage-ui) ;; *) return 1 ;; esac
    [ ! -L "$WAF_PARENT" ] && [ ! -L "$WAF_DIR" ] || return 1
    [ -e "$WAF_PARENT" ] || return 0
    waf_parent_valid || return 1
    if [ ! -e "$WAF_DIR" ]; then
        rmdir "$WAF_PARENT" 2>/dev/null || :
        return 0
    fi
    waf_directory_valid || return 1
    (
        CDPATH='' cd "$WAF_DIR" || exit 1
        [ "$(pwd -P)" = "$waf_physical" ] || exit 1
        for waf_file in $WAF_FILES; do
            rm -f "$waf_file" ".weread-$waf_file.new" || exit 1
        done
    ) || return 1
    # Mesquite may maintain its own session/cache files in this docroot.
    # Retain them and remove the directory only when empty.
    rmdir "$WAF_DIR" 2>/dev/null || :
    rmdir "$WAF_PARENT" 2>/dev/null || :
}

# The stock handler and property primary keys make this narrow migration
# safe and repeatable. Only the compatibility path calls it; never repair
# or rewrite other rows of the shared app registry.
register_app() {
    REGISTRATION_STATUS=registry-unavailable
    case "$WAF_DIR:$MESQUITE" in *[!a-zA-Z0-9_./:-]*) return 1 ;; esac
    [ -f "$APPREG" ] || return 1
    waf_directory_valid || return 1
    [ -f "$WAF_DIR/config.xml" ] && [ ! -L "$WAF_DIR/config.xml" ] || return 1
    REGISTRATION_STATUS=registry-write-failed
    sqlite3 "$APPREG" >/dev/null <<SQL
.bail on
.timeout 5000
BEGIN IMMEDIATE;
INSERT OR IGNORE INTO handlerIds(handlerId) VALUES ('$APP_ID');
INSERT OR REPLACE INTO properties(handlerId, name, value)
  VALUES ('$APP_ID', 'command', '$MESQUITE -l $APP_ID -c file://$WAF_DIR/');
INSERT OR REPLACE INTO properties(handlerId, name, value)
  VALUES ('$APP_ID', 'unloadPolicy', 'unloadOnPause');
INSERT OR REPLACE INTO properties(handlerId, name, value)
  VALUES ('$APP_ID', 'whisper-touch', 'supported');
COMMIT;
SQL
    [ "$?" -eq 0 ] || return 1
    REGISTRATION_STATUS=registered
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
    INPUT_MODE=mapped
    if [ -f "$APP_DIR/pagepress.mode" ]; then
        case "$(cat "$APP_DIR/pagepress.mode")" in
            mapped) ;;
            native) INPUT_MODE=native ;;
            *) log "invalid input mode; using mapped" ;;
        esac
    fi
    case "$INPUT_MODE" in
        mapped) HOST_INPUT=adapter ;;
        *) HOST_INPUT=system ;;
    esac
    # Mesquite's independent docroot has its own generated native config.
    return 0
}

request_stop() {
    : > "$STATE_DIR/exit_requested"
}

# Consume only an active session's USB request. Journal it before removing
# the marker so a read-only/unmounted USB filesystem cannot lose the exit.
stop_requested() {
    if [ -f "$APP_DIR/exit.request" ]; then
        if : > "$STATE_DIR/usb_exit_requested" && request_stop; then
            rm -f "$APP_DIR/exit.request" 2>/dev/null || :
            log "USB exit requested"
        fi
    fi
    [ -f "$STATE_DIR/exit_requested" ]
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

# Re-read the user's own Kindle PagePress preference with no hardware
# writes. Use a separate temp path from pagepress.sh's own atomic update so
# a wake/focus request cannot inherit a stale enabled marker.
refresh_pagepress_preference() {
    preference_file="$STATE_DIR/pagepress.preference"
    preference_tmp="$STATE_DIR/pagepress.preference.unknown.$$"
    printf 'unknown\n' > "$preference_tmp" &&
        mv -f "$preference_tmp" "$preference_file" || return 1
    [ -f "$STATE_DIR/pagepress.sh" ] || return 0
    if [ -f "$APP_DIR/diagnostics.enable" ]; then
        bounded_read sh "$STATE_DIR/pagepress.sh" preference "$STATE_DIR" \
            >/dev/null 2>> "$APP_DIR/diagnostics.log"
    else
        bounded_read sh "$STATE_DIR/pagepress.sh" preference "$STATE_DIR" >/dev/null 2>&1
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
        if ! record_alive "$STATE_DIR/reader"; then
            leftover_pid=$(find_mesquite) &&
                record_identity "$leftover_pid" "$STATE_DIR/reader"
        fi
        if record_alive "$STATE_DIR/reader" || [ -f "$STATE_DIR/mesquite_launch_attempted" ]; then
            run_bounded 5 lipc-set-prop "$MGR" stop "$APP_ID" >/dev/null 2>&1 || :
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

restore_pagepress() {
    if [ -f "$STATE_DIR/pagepress.sh" ]; then
        run_input "$STATE_DIR/pagepress.sh" restore
    elif [ -d "$STATE_DIR/pagepress-fsr" ]; then
        [ -f "$PAGEPRESS" ] && run_input "$PAGEPRESS" restore
    else
        return 0
    fi
}

# Cleanup is idempotent so a separate watchdog can repeat interrupted work.
cleanup() {
    rc=0
    log "cleanup begin"
    stop_reader || { log "reader stop failed"; rc=1; }
    restore_pagepress || { log "input restore failed"; rc=1; }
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
