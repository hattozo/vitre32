#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Fills Base/Res/Icons/Vitre32 from a ReactOS source tree.

    ImportReactOSIcons.py path/to/reactos

These icons and cursors are used where the user imported none from Windows.
Most are from the Tango project, the others are ReactOS's own. The script notes
the origin and the license of each file in Licenses/ReactOSIcons. Needs
ImageMagick.
"""
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

SHELL = "dll/win32/shell32/res/icons/"
EXPLORER = "base/shell/explorer/res/ico/"
USER = "win32ss/user/user32/resources/"
APPS = "base/applications/"
CPL = "dll/cpl/"

# Like Base/Res/Import/2000.ini: ReactOS numbers its icons as Windows does.
ICONS = """
folder inode-directory = {SHELL}4
folder-open = {SHELL}5
user-desktop = {SHELL}35
user-home folder-documents my-documents = {SHELL}235
folder-pictures = {SHELL}20
folder-music = {SHELL}237
folder-videos = {SHELL}238
computer my-computer = {SHELL}16
computer-shutdown = {SHELL}8240
network-workgroup my-network-places = {SHELL}18
network-server = {SHELL}19
user-trash = {SHELL}32
user-trash-full = {SHELL}33
drive-harddisk = {SHELL}9
drive-removable-media media-floppy = {SHELL}7
drive-optical media-optical = {SHELL}12
folder-remote network-drive = {SHELL}10
media-optical-audio = {SHELL}41
printer = {SHELL}17
folder-fonts preferences-desktop-font = {SHELL}39
control-panel preferences-system preferences-desktop settings = {SHELL}36
folder-programs programs applications-other applications-accessories applications-utilities applications-development applications-games applications-graphics applications-internet applications-multimedia applications-office applications-science applications-system = {SHELL}37
emblem-symbolic-link = {SHELL}30
unknown application-octet-stream = {SHELL}1
application-x-executable = {SHELL}3
text-x-generic text-plain = {SHELL}152
text-x-script application-x-shellscript text-x-python = {SHELL}153
application-json text-x-chdr text-x-c++hdr text-x-csrc text-x-c++src = {SHELL}151
application-x-sharedlib = {SHELL}154
x-office-document = {SHELL}2
font-x-generic = {SHELL}156
text-html = {SHELL}178
image-x-generic = {SHELL}226
audio-x-generic = {SHELL}225
video-x-generic = {SHELL}224
package-x-generic application-zip application-x-tar = {SHELL}167
documents = {SHELL}21
search system-search edit-find = {SHELL}23
help system-help help-browser = {SHELL}24
system-run = {SHELL}25
system-suspend = {SHELL}26
system-shutdown = {SHELL}28
system-log-out = {SHELL}45
dialog-password system-lock-screen unlock-computer switch-user = {SHELL}48
taskbar-settings preferences-desktop-taskbar = {SHELL}40
add-remove-programs system-software-install system-software-update = {SHELL}167
accessories-calculator = {APPS}calc/res/calc
utilities-terminal terminal org.xfce.terminal org.xfce.terminalemulator = base/shell/cmd/res/terminal
accessories-text-editor text-editor org.xfce.mousepad = {APPS}notepad/res/notepad
accessories-character-map = {APPS}charmap/res/charmap
accessories-magnifier = {APPS}magnify/res/magnify
accessories-paint = {APPS}mspaint/img/paint
system-file-manager org.xfce.filemanager org.xfce.thunar = {EXPLORER}101
system-search-files = {SHELL}134
image-viewer = {SHELL}226
applets-screenshooter = {SHELL}248
audio-player video-player multimedia-player = {SHELL}224
web-browser internet-web-browser = {SHELL}512
favorites = {SHELL}173
utilities-system-monitor = {APPS}taskmgr/res/taskmgr
preferences-desktop-display video-display preferences-desktop-theme preferences-desktop-wallpaper = {SHELL}250
preferences-desktop-mouse input-mouse = {SHELL}229
preferences-desktop-accessibility = {SHELL}194
system-users = {SHELL}220
audio-volume-high audio-volume-medium audio-volume-low = {APPS}sndvol32/resources/sndvol32
preferences-system-time clock = {CPL}timedate/resources/applet
preferences-desktop-keyboard input-keyboard = {CPL}main/resources/keyboard
preferences-desktop-sound audio-card = {CPL}mmsys/resources/4362
battery = {CPL}powercfg/resources/batteryfull
network-idle network-transmit-receive = {SHELL}49
network-offline network-error = {SHELL}11
dialog-warning = {USER}oic_bang
dialog-question = {USER}oic_ques
dialog-error = {USER}oic_hand
dialog-information = {USER}oic_note
start-here windows-logo = {USER}oic_reactos
"""

# Positions in the row of pictures for toolbars.
STRIP = "dll/win32/browseui/res/216.bmp"
STRIP_ICONS = {
    "go-previous": 0, "go-next": 1, "view-list-tree": 4, "edit-cut": 5, "edit-copy": 6, "edit-paste": 7,
    "edit-undo": 8, "edit-redo": 9, "edit-delete": 10, "document-new": 11, "document-open": 12,
    "document-save": 13, "document-save-as": 13, "document-properties": 15, "document-print": 19,
    "view-list-icons": 20, "view-list-compact": 22, "view-list-details": 23, "go-up": 28, "folder-new": 31,
}


def cursors():
    """The names of 2000.ini, with the names of ReactOS's files."""
    files = {
        "100": "normal", "101": "ibeam", "102": "wait", "103": "cross", "104": "up", "105": "sizenwse",
        "106": "sizenesw", "107": "sizewe", "108": "sizens", "109": "sizeall", "110": "no",
        "111": "appstarting", "112": "help", "114": "hand",
    }
    section = (ROOT / "Base/Res/Import/2000.ini").read_text().split("[Cursors]")[1].split("[")[0]
    for line in filter(None, section.splitlines()):
        names, source = line.split(" = ")
        program, number = source.split()
        fallback = {"106": "sizewe", "135": "sizens", "104": "normal"}
        yield names.split(), files[number] if program == "user32.dll" else fallback[number]


ROOT = Path(__file__).resolve().parent.parent
THEME = ROOT / "Base/Res/Icons/Vitre32"


def magick(*arguments):
    return subprocess.run(["magick", *map(str, arguments)], check=True, capture_output=True).stdout


def link(directory, names, suffix):
    for name in names[1:]:
        (directory / (name + suffix)).symlink_to(names[0] + suffix)


def write_icon(path, names):
    """Writes the images with the most colors, and tells whether there are any."""
    best = {}
    for line in magick("identify", "-format", "%p %w %h %[channels] %k\n", path).decode().splitlines():
        index, width, height, *rest = line.split()
        if width == height and int(width) in (16, 32, 48):
            colors = int(rest[-1])
            if int(width) not in best or colors >= best[int(width)][0]:
                best[int(width)] = (colors, index)
    for size, (_, index) in best.items():
        directory = THEME / f"{size}x{size}"
        magick(f"{path}[{index}]", "-strip", "-define", "png:exclude-chunks=date,time", f"PNG32:{directory / names[0]}.png")
        link(directory, names, ".png")
    return bool(best)


def write_cursor(path, names):
    data = path.read_bytes()
    count = struct.unpack_from("<H", data, 4)[0]
    entries = [struct.unpack_from("<BBBBHHII", data, 6 + 16 * i) for i in range(count)]
    index = max(range(count), key=lambda i: (entries[i][0] == 32, entries[i][6]))
    hot_x, hot_y = entries[index][4:6]
    size = magick("identify", "-format", "%w %h\n", path).decode().splitlines()[index]
    width, height = map(int, size.split())
    rgba = magick(f"{path}[{index}]", "-depth", "8", "rgba:-")
    pixels = [rgba[i:i + 4] for i in range(0, len(rgba), 4)]
    chunks = []
    for scale in (1, 2):
        header = struct.pack("<9I", 36, 0xFFFD0002, 24 * scale, 1, width * scale, height * scale, hot_x * scale, hot_y * scale, 0)
        body = b""
        for y in range(height * scale):
            for x in range(width * scale):
                red, green, blue, alpha = pixels[y // scale * width + x // scale]
                red, green, blue = ((c * alpha + 127) // 255 for c in (red, green, blue))
                body += struct.pack("<I", alpha << 24 | red << 16 | green << 8 | blue)
        chunks.append((24 * scale, header + body))
    position = 16 + 12 * len(chunks)
    contents = b""
    for nominal, chunk in chunks:
        contents += struct.pack("<3I", 0xFFFD0002, nominal, position)
        position += len(chunk)
    directory = THEME / "cursors"
    (directory / names[0]).write_bytes(b"Xcur" + struct.pack("<3I", 16, 0x10000, len(chunks)) + contents + b"".join(c for _, c in chunks))
    link(directory, names, "")


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    source = Path(sys.argv[1])
    shutil.rmtree(THEME, ignore_errors=True)
    for name in ("16x16", "32x32", "48x48", "cursors"):
        (THEME / name).mkdir(parents=True)
    licenses = ROOT / "Licenses/ReactOSIcons"
    licenses.mkdir(parents=True, exist_ok=True)
    folder = source / SHELL / "Icon_Licence"
    tango = set(re.findall(r"^(\d+)\.ico", (folder / "Tango.txt").read_text(), re.M))

    origins = {"CC BY-SA 2.5": [], "GPL 2.0": []}
    for line in ICONS.format(**globals()).strip().splitlines():
        names, file = line.split(" = ")
        path = source / (file + ".ico")
        if not write_icon(path, names.split()):
            sys.exit(f"{path} has no image of a usual size")
        is_tango = file.startswith(SHELL) and path.stem in tango
        origins["CC BY-SA 2.5" if is_tango else "GPL 2.0"].append(f"{names.split()[0]}: {file}.ico")
    for name, position in STRIP_ICONS.items():
        magick(source / STRIP, "-crop", f"16x16+{16 * position}+0", "+repage", "-transparent", "magenta", f"PNG32:{THEME / '16x16' / name}.png")
        origins["GPL 2.0"].append(f"{name}: {STRIP}, number {position}")
    for names, file in cursors():
        write_cursor(source / USER / f"ocr_{file}.cur", names)
        origins["GPL 2.0"].append(f"cursors/{names[0]}: {USER}ocr_{file}.cur")

    (THEME / "index.theme").write_text(
        "[Icon Theme]\nName=Vitre32\nComment=Icons from ReactOS and the Tango project\nInherits=Adwaita,hicolor\nDirectories=16x16,32x32,48x48\n"
        "\n[16x16]\nSize=16\nType=Fixed\n\n[32x32]\nSize=32\nType=Fixed\n\n[48x48]\nSize=48\nType=Threshold\nThreshold=16\n")
    shutil.copy(folder / "COPYING", licenses / "CC-BY-SA-2.5.txt")
    shutil.copy(source / "COPYING", licenses / "GPL-2.0.txt")
    commit = subprocess.run(["git", "-C", source, "rev-parse", "HEAD"], check=True, capture_output=True, text=True).stdout.strip()
    text = (
        "The files in Base/Res/Icons/Vitre32 are not under Vitre32's own license.\n"
        f"They were converted by Tools/ImportReactOSIcons.py from the source of ReactOS,\nhttps://github.com/reactos/reactos, commit {commit}.\n\n"
        "Those under CC BY-SA 2.5 are by the Tango Desktop Project, http://tango-project.org.\n"
        "The others are by the ReactOS project and its contributors. The images were\nchanged only in their file format. Links to a file are the same image.\n")
    for license, files in origins.items():
        text += f"\n{license}\n" + "".join(f"    {file}\n" for file in files)
    (licenses / "README.txt").write_text(text)


main()
