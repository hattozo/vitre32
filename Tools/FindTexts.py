#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Finds out where Windows has the texts that our programs show.

A text has the same place in Windows in every language. So Base/Res/Languages/<version>.ini
has nothing but places and our own English texts, and ImportWindows takes the translations
from an ISO in another language.

    ImportWindows --texts FILE.mui... > english.txt     # of the English version
    Tools/FindTexts.py 7 english.txt [other.txt]        # writes Base/Res/Languages/7.ini
    Tools/FindTexts.py --missing 7 LANGUAGE             # what neither Windows nor we have

With the same files of another language, it can tell which of several places is the usual
one. Paths must begin at the root of Windows' disk, so run ImportWindows from there.
"""
import collections
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Base/Res/Languages")
LITERAL = r'"((?:[^"\\\n]|\\.)*)"'
LITERALS = r"(?:" + LITERAL + r"\s*)+"
CALL = re.compile(r"\b(?:tr|Tr|T|QT_TR_NOOP|Translated)\(\s*(" + LITERALS + r")[,)]|"
                  r"\b(?:translate|QT_TRANSLATE_NOOP)\(\s*" + LITERAL + r"\s*,\s*(" + LITERALS + r")[,)]")
# A file that does this has tables whose texts are translated where they are used.
LATER = re.compile(r"\b(?:tr|Tr|Translated)\((?!char )[A-Za-z*][^\"\n]*\)")

# Which files a program of ours should rather take its texts from
PREFERRED = {
    "Applications/Paint": ["mspaint.exe", "uiribbon"],
    "Applications/Notepad": ["notepad.exe"],
    "Applications/WordPad": ["wordpad.exe"],
    "Applications/Calculator": ["calc.exe"],
    "Applications/SystemMonitor": ["taskmgr.exe"],
    "Applications/FileManager": ["shell32.dll", "explorerframe.dll", "browseui.dll", "themecpl.dll", "powercpl.dll", "netcenter.dll", "usercpl.dll", "actioncenter"],
    "Applications/Games": ["solitaire.exe", "minesweeper.exe", "freecell.exe", "hearts.exe", "spidersolitaire.exe", "mahjong.exe"],
    "Applications/MediaPlayer": ["wmploc.dll"],
    "Applications/Console": ["gpedit.dll", "filemgmt.dll", "mmc.exe", "mmcndmgr.dll", "eventvwr", "miguiresource.dll", "dmdskres.dll", "taskschd", "localsec.dll", "sysmon.ocx", "wdc.dll"],
    "Applications/DeviceManager": ["devmgr.dll", "newdev.dll"],
    "Applications/DisplaySettings": ["display.dll", "themecpl.dll", "themeui.dll", "desk.cpl"],
    "Applications/SoundSettings": ["mmsys.cpl"],
    "Applications/MouseSettings": ["main.cpl"],
    "Applications/TabletSettings": ["tabletpc.cpl"],
    "Applications/TaskbarSettings": ["explorer.exe", "taskbarcpl.dll"],
    "Applications/VolumeMixer": ["sndvol.exe"],
    "Applications/ClockSettings": ["timedate.cpl"],
    "Applications/ImageViewer": ["photoviewer.dll"],
    "Applications/SystemProperties": ["sysdm.cpl", "systemcpl.dll"],
    "Applications/Shot": ["snippingtool.exe"],
    "Applications/Applets/SystemConfiguration": ["msconfig.exe"],
    "Applications/Applets/StickyNotes": ["stikynot.exe"],
    "Applications/Applets/Magnifier": ["magnify.exe"],
    "Applications/Applets/CharacterMap": ["charmap.exe"],
    "Applications/Applets/Cleanup": ["cleanmgr.exe"],
    "Applications/Applets/Backup": ["sdcpl.dll", "sdengin2.dll", "sdrsvc"],
    "Applications/Applets/SystemInformation": ["msinfo32.exe"],
    "Applications/Applets/Recorder": ["soundrecorder.exe"],
    "Services/Taskbar": ["explorer.exe", "authui.dll", "shell32.dll", "batmeter.dll", "stobject.dll", "van.dll", "pnidui.dll"],
    "Services/Sidebar": ["sidebar.exe"],
    "Services/WindowServer": ["user32.dll"],
    "Services/LockScreen": ["authui.dll"],
    "Services/Login": ["authui.dll"],
    "Services/PolkitAgent": ["authui.dll"],
    "Services/Recovery": ["recenv.exe", "startrep.exe"],
    "Libraries/LibVitreShell/StatusMessages": ["winlogon.exe", "wininit.exe", "services.exe", "authui.dll"],
    "Libraries/LibVitreShell/LogonView": ["authui.dll"],
    "Libraries/LibVitreExplorer": ["shell32.dll", "explorerframe.dll", "comdlg32.dll"],
    "Libraries/LibVitreSavers": ["bubbles.scr", "mystify.scr", "ribbons.scr", "sstext3d.scr", "photoscreensaver.scr"],
}
MAYBE = set()  # may be no texts at all
USUAL = ["shell32.dll", "explorerframe.dll", "explorer.exe", "comdlg32.dll", "comctl32.dll", "user32.dll", "browseui.dll", "ieframe.dll", "mspaint.exe", "notepad.exe"]


def unescaped(text):
    def one(match):
        what = match[1]
        if len(what) > 1:
            return chr(int(what[1:], 16))
        return {"n": "\n", "t": "\t"}.get(what, what)
    return re.sub(r"\\(x[0-9a-fA-F]{2}|u[0-9a-fA-F]{4}|.)", one, text)


def joined(literals):
    return unescaped("".join(re.findall(LITERAL, literals)))


def our_texts():
    """Each text with the files that have it."""
    found = collections.defaultdict(list)
    files = []
    for directory in ("Applications", "Services", "Libraries", "Plugins"):
        for ending in ("cpp", "h"):
            files += glob.glob(os.path.join(ROOT, directory, "**/*." + ending), recursive=True)
    for path in sorted(files):
        with open(path, encoding="utf-8") as file:
            code = file.read()
        name = os.path.relpath(path, ROOT)
        # Comments may quote things.
        code = re.sub(r"^\s*//.*$", "", code, flags=re.M)
        for match in CALL.finditer(code):
            found[joined(match[1] or match[4])].append(name)
        if path.endswith("LibVitreCore/Phrases.cpp"):
            for literal in re.findall(LITERAL, code[code.index("s_phrases[]"):code.index("};")]):
                found[unescaped(literal)].append(name)
        elif LATER.search(code):
            for literal in re.findall(LITERAL, code):
                text = unescaped(literal)
                if text not in found and re.match(r"&?[A-Z]|[a-z]+ ", text) and not re.search(r"[/;={}<>_]|::|\.(?:ini|png)$", text):
                    found[text].append(name)
                    MAYBE.add(text)
    for path in sorted(glob.glob(os.path.join(ROOT, "**/*.desktop*"), recursive=True)):
        name = os.path.relpath(path, ROOT)
        if name.startswith("Build") or name.startswith("build"):
            continue
        with open(path, encoding="utf-8") as file:
            for line in file:
                match = re.match(r"(?:Name|GenericName|Comment|X-Vitre32-(?:Name|Comment)-\w+)=(.*)", line)
                if match:
                    found[match[1]].append(name)
    return {text: names for text, names in found.items() if re.search(r"[A-Za-z]{2}", text)}


def read_texts(path):
    texts = collections.OrderedDict()
    current = None
    with open(path, encoding="utf-8", errors="replace") as file:
        for line in file:
            line = line.rstrip("\n")
            if line.startswith("[") and line.endswith("]"):
                current = general(line[1:-1])
                continue
            place, _, text = line.partition(" = ")
            if current:
                texts[(current, place)] = unescaped(text)
    return texts


def general(path):
    """Without what is different in each language and build of Windows."""
    path = re.sub(r"^\./", "", path)
    parts = path.split("/")
    if "winsxs" in parts:
        if parts[2] == "Backup":
            return None
        return "Windows/winsxs/*.resources_*/" + parts[-1]
    if len(parts) > 1 and re.fullmatch(r"[a-z]{2,3}(-[A-Za-z]{4})?-[A-Z]{2}", parts[-2]):
        parts[-2] = "*"
    return "/".join(parts)


def compared(text):
    """As far as two texts have to be the same."""
    text = text.split("\t")[0] if not text.startswith("\t") else text
    count = 0

    def number(match):
        nonlocal count
        if match[1]:
            return "%" + match[1]
        count += 1
        return "%" + str(count)
    text = re.sub(r"%(?:(\d)(?:![^!]*!)?|[-+#0-9.hlwI]*[sSdiucCxXf])", number, text)
    text = re.sub(r"&(?!&)", "", text).replace("&&", "&").replace("\u2026", "...").replace("\u2019", "'").replace("\xa0", " ")
    text = re.sub(r"</?A[^>]*>", "", text, flags=re.I)
    return re.sub(r"\s+", " ", text).strip().lower()


def loosely(text):
    return re.sub(r"[.: ]+$", "", compared(text))


def written(text):
    return text.replace("\\", "\\\\").replace("\n", "\\n").replace("\t", "\\t")


def find(version, english, other):
    english = read_texts(english)
    other = read_texts(other) if other else {}
    same = collections.defaultdict(list)
    similar = collections.defaultdict(list)
    for place, text in english.items():
        if other and place not in other:
            continue
        same[compared(text)].append(place)
        similar[loosely(text)].append(place)
    chosen = collections.defaultdict(list)
    missing = 0
    for text, names in our_texts().items():
        places = same.get(compared(text)) or similar.get(loosely(text))
        if not places:
            missing += 1
            continue
        votes = collections.Counter(loosely(re.sub(r" ?\(&.\)", "", other.get(place, ""))) for place in places)
        wanted = [file for start, files in PREFERRED.items() if any(name.startswith(start) for name in names) for file in files]

        def rank(place):
            file = os.path.basename(place[0]).lower()
            theirs = english[place].split("\t")[0]
            return (
                next((i for i, name in enumerate(wanted) if file.startswith(name)), 50),
                ("&" in text) != ("&" in theirs),
                -votes[loosely(re.sub(r" ?\(&.\)", "", other.get(place, "")))],
                re.sub(r"&", "", theirs) != re.sub(r"&", "", text),
                next((i for i, name in enumerate(USUAL) if file.startswith(name)), 50),
                place[0].startswith("Boot/"),
                "winsxs" in place[0],
                place,
            )
        best = min(places, key=rank)
        chosen[best[0]].append((best[1], text))
    # By the names of the color schemes, the importer knows which is which.
    for place, text in english.items():
        if os.path.basename(place[0]).lower().startswith("themeui.dll") and re.fullmatch(r"S8[0-4]\d", place[1]) and "winsxs" not in place[0]:
            if (place[1], text) not in chosen[place[0]]:
                chosen[place[0]].append((place[1], text))
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, version + ".ini"), "w", encoding="utf-8") as file:
        file.write("# SPDX-License-Identifier: BSD-2-Clause\n# Made by Tools/FindTexts.py: where Windows " + version
                   + " has the texts of our programs, which are\n# translated in the same places of its other languages.\n")
        for path in sorted(chosen):
            file.write("\n[" + path + "]\n")
            for place, text in sorted(chosen[path]):
                file.write(place + " = " + written(text) + "\n")
    print(sum(map(len, chosen.values())), "texts in", len(chosen), "files,", missing, "are not in Windows", version)


def known(path):
    texts = set()
    if os.path.exists(path):
        with open(path, encoding="utf-8") as file:
            for line in file:
                if not line.startswith("#") and "\t" in line:
                    texts.add(unescaped(line.split("\t")[0]))
    return texts


def show_missing(version, language):
    texts = known(os.path.join(OUT, language + ".txt"))
    with open(os.path.join(OUT, version + ".ini"), encoding="utf-8") as file:
        for line in file:
            if " = " in line and not line.startswith("#"):
                texts.add(unescaped(line.rstrip("\n").split(" = ", 1)[1]))
    for text in our_texts():
        if text not in texts:
            print(("? " if text in MAYBE else "") + written(text))


if len(sys.argv) == 4 and sys.argv[1] == "--missing":
    show_missing(sys.argv[2], sys.argv[3])
elif len(sys.argv) in (3, 4):
    find(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) == 4 else None)
else:
    sys.exit(__doc__)
