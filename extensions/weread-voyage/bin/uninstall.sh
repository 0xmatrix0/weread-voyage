#!/bin/sh

BIN_DIR=$(CDPATH='' cd "$(dirname "$0")" && pwd -P) || exit 1
. "$BIN_DIR/common.sh"

: > "$APP_DIR/uninstall.request" || exit 1

# Exit/recover before touching the registry, so an active app and any GUI
# changes cannot be left behind when the extension directory is removed.
if ! sh "$BIN_DIR/exit.sh" --recover-only; then
    notice "WeRead: retry recovery before uninstall"
    exit 1
fi
if ! unregister_app; then
    notice "WeRead: unregister failed"
    exit 1
fi
# Delete only data created by our optional native host.
if ! rm -f "$DATA_DIR/cookies.txt"; then
    notice "WeRead: cookie cleanup failed"
    exit 1
fi
rmdir "$DATA_DIR" 2>/dev/null || :
rm -f "$APP_DIR/uninstall.request" || exit 1
notice "WeRead: uninstall complete"
