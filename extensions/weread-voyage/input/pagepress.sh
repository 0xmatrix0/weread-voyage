#!/bin/sh
# The Voyage exposes its four pressure areas as two keys: KEY_PAGEUP (104)
# and KEY_PAGEDOWN (109). Let the window system deliver these normally.
# This script manages only the FSR driver's LIPC enable properties.

service=com.lab126.deviced
properties='fsrkeypadEnable fsrkeypadPrevEnable fsrkeypadNextEnable'
sys_input=${PAGEPRESS_SYS_INPUT_DIR:-/sys/class/input}
word_bits=${PAGEPRESS_WORD_BITS:-$(getconf LONG_BIT 2>/dev/null)}
case "$word_bits" in
    32|64) ;;
    *) word_bits=32 ;; # Voyage is a 32-bit ARM device.
esac

log() {
    printf 'PagePress: %s\n' "$*" >&2
}

has_key() {
    # Linux sysfs prints the KEY bitmap as high-to-low native words, with
    # leading zeroes omitted from each word. Inspect only the relevant nibble.
    awk -v code="$2" -v bits="$word_bits" '
        NF {
            word = NF - int(code / bits)
            if (word < 1) exit
            offset = length($word) - int((code % bits) / 4)
            if (offset < 1) exit
            digit = index("0123456789abcdef", tolower(substr($word, offset, 1))) - 1
            if (digit >= 0) found = int(digit / (2 ^ (code % 4))) % 2
            exit
        }
        END { exit (found ? 0 : 1) }
    ' "$1"
}

discover() {
    found=1
    for event in "$sys_input"/event*; do
        [ -r "$event/device/name" ] || continue
        [ "$(cat "$event/device/name")" = fsr_keypad ] || continue
        keys="$event/device/capabilities/key"
        if [ ! -r "$keys" ] || ! has_key "$keys" 104 || ! has_key "$keys" 109; then
            log "FSR device ${event##*/} lacks verified 104/109 capabilities"
            continue
        fi
        printf '/dev/input/%s\n' "${event##*/}"
        found=0
    done
    return "$found"
}

get_property() {
    value=$(lipc-get-prop "$service" "$1" 2>/dev/null) || return 1
    case "$value" in
        0|1) printf '%s\n' "$value" ;;
        *) return 1 ;;
    esac
}

restore() {
    [ -d "$journal" ] || return 0
    failed=0
    # Restore in reverse enable order. A record is removed only after the
    # original state has been confirmed, so interrupted cleanup is retryable.
    for property in fsrkeypadNextEnable fsrkeypadPrevEnable fsrkeypadEnable; do
        record="$journal/$property"
        [ -f "$record" ] || continue
        original=$(cat "$record")
        if [ "$original" != 0 ]; then
            log "invalid recovery record for $property"
            failed=1
            continue
        fi
        if ! current=$(get_property "$property"); then
            log "cannot read $property for recovery"
            failed=1
            continue
        fi
        if [ "$current" != "$original" ]; then
            lipc-set-prop "$service" "$property" "$original" >/dev/null 2>&1 || :
            if ! readback=$(get_property "$property"); then
                log "$property restore readback=unavailable source=lipc"
                failed=1
                continue
            fi
            log "$property restore readback=$readback source=lipc"
            if [ "$readback" != "$original" ]; then
                log "could not restore $property"
                failed=1
                continue
            fi
            log "restored $property=$original"
        else
            log "$property restore readback=$current source=lipc already restored"
        fi
        if ! rm -f "$record"; then
            log "could not clear recovery record for $property"
            failed=1
        fi
    done
    if [ "$failed" = 0 ]; then
        # A temporary record left by an interrupted atomic write is not active.
        rm -f "$journal/.pending" || return 1
        rmdir "$journal" || return 1
    fi
    return "$failed"
}

enable() {
    if ! device=$(discover); then
        log 'FSR keypad with both page keys not found; leaving input settings intact'
        return 0
    fi
    log "detected FSR device $device (104: previous, 109: next)"

    # Verify we can read each setting before changing anything. A missing
    # property or service must not leave partially enabled hardware behind.
    to_enable=''
    unreadable=0
    for property in $properties; do
        if ! original=$(get_property "$property"); then
            log "$property initial=unavailable source=lipc"
            unreadable=1
            continue
        fi
        log "$property initial=$original source=lipc"
        if [ "$original" = 0 ]; then
            to_enable="$to_enable $property"
        fi
    done
    if [ "$unreadable" = 1 ]; then
        log 'FSR enable skipped: original values cannot all be confirmed'
        return 0
    fi
    if [ -z "$to_enable" ]; then
        log 'FSR already enabled (all three properties read back as 1)'
        return 0
    fi

    if ! mkdir -p "$journal"; then
        log 'cannot create FSR recovery directory'
        return 1
    fi
    # Journal every original disabled setting before changing any property.
    # A repeated enable during the same session retains prior records.
    for property in $to_enable; do
        [ -f "$journal/$property" ] && continue
        if ! (umask 077; printf '0\n' > "$journal/.pending") ||
                ! mv -f "$journal/.pending" "$journal/$property"; then
            log 'cannot persist FSR recovery record'
            return 1
        fi
    done
    for property in $to_enable; do
        set_status=0
        lipc-set-prop "$service" "$property" 1 >/dev/null 2>&1 || set_status=$?
        readback=$(get_property "$property") || readback=unavailable
        log "$property set_status=$set_status enable readback=$readback source=lipc"
        if [ "$readback" != 1 ]; then
            log "could not enable $property; rolling back temporary settings"
            restore
            return 1
        fi
        log "enabled $property=1"
    done
    log 'FSR enable completed'
    return 0
}

case "${1:-}" in
    discover)
        discover
        exit $?
        ;;
    enable|restore)
        [ -n "${2:-}" ] && [ -d "$2" ] || {
            log 'an existing session state directory is required'
            exit 2
        }
        journal="$2/pagepress-fsr"
        "$1"
        exit $?
        ;;
    *)
        printf 'Usage: %s discover | enable STATE_DIR | restore STATE_DIR\n' "$0" >&2
        exit 2
        ;;
esac
