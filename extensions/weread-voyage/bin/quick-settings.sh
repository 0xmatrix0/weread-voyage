#!/bin/sh

# This entry receives one screen-width from the native GTK control. The
# host runs it in its own process group, with a bounded asynchronous wait.
# libpillow's stock Custom Dialog interface expects nested JSON as a string.
[ "$#" -eq 1 ] || exit 2
width=$1
case "$width" in ''|0*|*[!0-9]*) exit 2 ;; esac
[ "${#width}" -le 4 ] && [ "$width" -gt 0 ] && [ "$width" -le 4096 ] || exit 2

# The helper is provided only in normal mode. Check the cheap, current
# session markers as well, without polling or starting Kindle services.
STATE_DIR=${WEREAD_RUN_DIR:-/var/run/weread-voyage}/session
IFS= read -r mode < "$STATE_DIR/launch_mode" || exit 1
IFS= read -r backend < "$STATE_DIR/backend" || exit 1
[ "$mode" = normal ] && [ "$backend" = gtk ] || exit 1
[ ! -f "$STATE_DIR/exit_requested" ] || exit 1

# Only the fixed stock case and a validated numeric width are dispatched.
payload='{"name":"quick_actions","clientParams":"{\"show\":true,\"position\":{\"x\":0,\"y\":0},\"width\":'"$width"'}"}'
exec lipc-set-prop -s com.lab126.pillow customDialog "$payload"
