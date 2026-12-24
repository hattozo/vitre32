#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Runs the Vitre32 desktop from the build directory, without installing it.
# On a text console it uses the whole screen; under X11 or Wayland it opens a
# window. Set BUILD to use a build directory other than Build.
set -eu
root=$(cd "$(dirname "$0")" && pwd)
build=${BUILD:-$root/Build}
if [ ! -x "$build/Bin/SessionManager" ]; then
    echo "Run.sh: Vitre32 is not built yet. Run: cmake -B Build -G Ninja && cmake --build Build" >&2
    exit 1
fi
export VITRE32_RES_DIR="$root/Base/Res"
export QT_PLUGIN_PATH="$build/QtPlugins${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
# Vitre32's own programs, for the start menu and for opening files.
export XDG_DATA_DIRS="$build/Share:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"

# The KDE sessions of this user, other than the one that this runs in.
kde_sessions() {
    loginctl list-sessions --no-legend 2>/dev/null | while read -r session rest; do
        [ "$session" != "${XDG_SESSION_ID:-}" ] || continue
        loginctl show-session "$session" -p Name -p Desktop -p Class -p State 2>/dev/null | {
            name='' desktop='' class='' state=''
            while IFS='=' read -r key value; do
                case $key in
                Name) name=$value ;;
                Desktop) desktop=$value ;;
                Class) class=$value ;;
                State) state=$value ;;
                esac
            done
            if [ "$name" = "$(id -un)" ] && [ "$desktop" = KDE ] && [ "$class" = user ] && [ "$state" != closing ]; then
                echo "$session"
            fi
        }
    done
}

# Two desktops of one user get in each other's way: they share one message bus,
# and with it the programs for sharing the screen and for passwords.
if [ -z "${WAYLAND_DISPLAY:-}${DISPLAY:-}" ] && [ -t 0 ] && command -v loginctl >/dev/null && [ -n "$(kde_sessions)" ]; then
    echo "KDE is still running on another screen of this computer (Ctrl+Alt+F1 to F6)."
    echo "Logging out of it first avoids problems. Programs there can still ask to save."
    printf 'Log out of KDE now? [y/N] '
    read -r answer || answer=
    case $answer in
    [yY]*)
        dbus-send --session --type=method_call --dest=org.kde.Shutdown /Shutdown org.kde.Shutdown.logout || true
        printf 'Waiting for KDE to end'
        seconds=0
        while [ -n "$(kde_sessions)" ]; do
            if [ "$seconds" -ge "${KDE_TIMEOUT:-30}" ]; then
                echo
                echo "KDE has not ended. A program there may be asking about unsaved work." >&2
                echo "Answer it on KDE's screen, then run this again." >&2
                exit 1
            fi
            printf .
            sleep 1
            seconds=$((seconds + 1))
        done
        echo
        # The login screen comes up, and may take the monitor.
        sleep 2
        loginctl activate "${XDG_SESSION_ID:-}" 2>/dev/null || true
        sleep 1
        ;;
    esac
fi
exec "$build/Bin/SessionManager" "$@"
