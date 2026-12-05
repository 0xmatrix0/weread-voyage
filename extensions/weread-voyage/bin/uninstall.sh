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
if ! remove_waf; then
    notice "WeRead: compatibility resource cleanup failed"
    exit 1
fi

# The GTK host stores its cookies and certificate cache under our private
# directory. Never follow a replacement parent link or accept a broader path
# such as /var/local, where the system certificate database is located.
cleanup_private_data() {
    case "$DATA_DIR" in
        /*/weread-voyage) ;;
        *) return 1 ;;
    esac
    [ ! -L "$DATA_DIR" ] || return 1
    [ -e "$DATA_DIR" ] || return 0
    [ -d "$DATA_DIR" ] || return 1
    (
        CDPATH='' cd "$DATA_DIR" || exit 1
        case "$(pwd -P)" in
            /*/weread-voyage) ;;
            *) exit 1 ;;
        esac
        rm -f cookies.txt || exit 1
        # A cache link is unlinked; rm -rf never follows links encountered
        # inside the cache directory.
        if [ -L certman ]; then
            rm -f certman
        else
            rm -rf certman
        fi
    ) || return 1
    rmdir "$DATA_DIR" 2>/dev/null || :
}

if ! cleanup_private_data; then
    notice "WeRead: private data cleanup failed"
    exit 1
fi
rm -f "$APP_DIR/uninstall.request" || exit 1
notice "WeRead: uninstall complete"
