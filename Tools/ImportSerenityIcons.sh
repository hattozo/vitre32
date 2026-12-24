#!/bin/sh
# SPDX-License-Identifier: BSD-2-Clause
# Fills Base/Res/Icons/Vitre32 from a SerenityOS source tree, renaming the icons
# to what the freedesktop.org icon naming specification calls them:
#   Tools/ImportSerenityIcons.sh path/to/serenity
set -eu
source=$1/Base/res/icons
target=$(cd "$(dirname "$0")/.." && pwd)/Base/Res/Icons/Vitre32

for size in 16x16 32x32; do
    mkdir -p "$target/$size"
    # SerenityOS's name, then the names here.
    while read -r from names; do
        [ -n "$from" ] && [ -f "$source/$size/$from.png" ] || continue
        for name in $names; do
            cp "$source/$size/$from.png" "$target/$size/$name.png"
        done
    done <<'MAP'
app-terminal utilities-terminal terminal org.xfce.terminal org.xfce.terminalemulator
app-file-manager system-file-manager org.xfce.filemanager org.xfce.thunar
app-text-editor accessories-text-editor text-editor org.xfce.mousepad
app-browser web-browser internet-web-browser
app-calculator accessories-calculator
app-calendar x-office-calendar
app-character-map accessories-character-map
app-help help-browser system-help
app-image-viewer image-viewer
app-mail internet-mail
app-magnifier accessories-magnifier
app-run system-run
app-screenshot applets-screenshooter
app-settings preferences-system preferences-desktop
app-display-settings preferences-desktop-display video-display
app-keyboard-settings preferences-desktop-keyboard input-keyboard
app-mouse preferences-desktop-mouse input-mouse
app-font-editor preferences-desktop-font
app-system-monitor utilities-system-monitor
app-sound-player audio-player
app-video-player video-player
app-user-settings system-users
key dialog-password
key system-lock-screen
demos applications-science
development applications-development
games applications-games
graphics applications-graphics
internet applications-internet
network network-workgroup
multimedia applications-multimedia
office applications-office
utilities applications-utilities applications-accessories
gear applications-system
themes preferences-desktop-theme
theming-effects preferences-desktop-theme
workspaces preferences-desktop-workspaces
app-analog-clock preferences-system-time clock
animation-effects preferences-desktop-effects
no-wallpaper vitre32-no-wallpaper
app-screenshot applets-screenshooter
desktop user-desktop
power system-shutdown
shutdown system-shutdown
audio-volume-high audio-volume-high
audio-volume-medium audio-volume-medium
audio-volume-low audio-volume-low
audio-volume-muted audio-volume-muted
go-back go-previous
go-forward go-next
go-up go-up
go-down go-down
go-home go-home
go-first go-first
go-last go-last
reload view-refresh
edit-copy edit-copy
edit-cut edit-cut
paste edit-paste
delete edit-delete
rename edit-rename
undo edit-undo
redo edit-redo
find edit-find
select-all edit-select-all
new document-new
new-window window-new
new-tab tab-new
mkdir folder-new
open document-open
open-recent document-open-recent
save document-save
save-as document-save-as
properties document-properties
stop process-stop media-playback-stop
play media-playback-start
pause media-playback-pause
edit-rotate-ccw object-rotate-left
edit-rotate-cw object-rotate-right
edit-flip-horizontal object-flip-horizontal
edit-flip-vertical object-flip-vertical
fit-image-to-view zoom-fit-best
scale vitre32-scale
kill vitre32-kill
stop-hand vitre32-stop
continue vitre32-continue
network-connected network-idle
network-disconnected network-offline
zoom-in zoom-in
zoom-out zoom-out
zoom-reset zoom-original
fullscreen view-fullscreen
icon-view view-list-icons
table-view view-list-details
columns-view view-list-columns
window-close window-close
window-restore window-restore
downward-triangle window-minimize
upward-triangle window-maximize
move transform-move
filetype-folder folder inode-directory
filetype-folder-open folder-open
home-directory user-home
hard-disk drive-harddisk
trash-can user-trash user-trash-full
recycle-bin user-trash user-trash-full
downloads folder-download
filetype-text text-x-generic text-plain
filetype-executable application-x-executable
filetype-shell text-x-script application-x-shellscript
filetype-image image-x-generic
filetype-sound audio-x-generic
filetype-video video-x-generic
filetype-archive package-x-generic application-zip application-x-tar
filetype-html text-html
filetype-pdf application-pdf
filetype-markdown text-markdown
filetype-python text-x-python
filetype-c text-x-csrc
filetype-cplusplus text-x-c++src
filetype-header text-x-chdr text-x-c++hdr
filetype-json application-json
filetype-font font-x-generic
filetype-spreadsheet x-office-spreadsheet
filetype-presenter x-office-presentation
filetype-unknown unknown application-octet-stream
msgbox-error dialog-error
msgbox-information dialog-information
msgbox-question dialog-question
msgbox-warning dialog-warning
MAP
done

for name in pi eulers_number phi; do
    cp "$source/calculator/$name.png" "$target/16x16/vitre32-$name.png"
done

cat > "$target/index.theme" <<'THEME'
[Icon Theme]
Name=Vitre32
Comment=The icons of SerenityOS
Inherits=Adwaita,hicolor
Directories=16x16,32x32

[16x16]
Size=16
Type=Fixed

[32x32]
Size=32
Type=Threshold
Threshold=8
THEME
