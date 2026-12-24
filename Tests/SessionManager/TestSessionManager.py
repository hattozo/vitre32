#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Checks what a session does to its surroundings, with stand-ins for all of
them:
    TestSessionManager.py path/to/Run.sh path/to/programs path/to/RunHeadless.sh
"""
import os
import pty
import subprocess
import sys
import tempfile

failures = []


def check(condition, text):
    print("ok   " if condition else "FAIL ", text, flush=True)
    if not condition:
        failures.append(text)


def write(path, text):
    with open(path, "w") as file:
        file.write(text)
    os.chmod(path, 0o755)


def session(home, programs, run_headless, before):
    """Runs a session for a moment. Returns the calls that it made."""
    log = home + "/calls"
    open(log, "w").close()
    tools = home + "/tools"
    write(tools + "/systemctl", f'#!/bin/sh\necho "systemctl $*" >> {log}\ncase "$*" in *show-environment*) cat <<\'END\'\n{before}\nEND\n;; esac\n')
    write(tools + "/dbus-update-activation-environment",
          f'#!/bin/sh\necho "update $*" >> {log}\necho "desktop $XDG_CURRENT_DESKTOP ${{KDE_SESSION_VERSION:-}} ${{GNOME_DESKTOP_SESSION_ID:-}}" >> {log}\n')
    environment = os.environ | {"HOME": home, "XDG_DATA_HOME": home + "/data", "PATH": tools + ":" + os.environ["PATH"],
                                "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=/nonexistent", "GSETTINGS_BACKEND": "memory"}
    for name in ("WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "VITRE32_NESTED", "KDE_SESSION_VERSION", "GNOME_DESKTOP_SESSION_ID"):
        environment.pop(name, None)
    script = f'"{programs}/SessionManager" --components & sleep 1.5; kill $!; wait $!'
    subprocess.run([run_headless, programs + "/WindowServer", "dbus-run-session", "--", "sh", "-c", script],
                   env=environment, timeout=40, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    with open(log) as file:
        return file.read().splitlines()


def run_sh(home, run, answer, kde_ends):
    """Runs Run.sh on a console with a KDE session beside it."""
    log = home + "/calls"
    open(log, "w").close()
    tools = home + "/tools"
    state = home + "/kde"
    open(state, "w").close()
    write(tools + "/loginctl", f'''#!/bin/sh
echo "loginctl $*" >> {log}
case $1 in
list-sessions) [ -e {state} ] && echo "2 1000 me seat0 1 user tty2 no -"; echo "3 1000 me - 1 manager - no -"; echo "4 1000 me seat0 1 user tty3 no -" ;;
show-session) echo "Name=$(id -un)"; echo Class=user; echo State=online; [ "$2" = 2 ] && echo Desktop=KDE || echo Desktop= ;;
esac
''')
    write(tools + "/dbus-send", f'#!/bin/sh\necho "dbus-send $*" >> {log}\n' + (f"rm -f {state}\n" if kde_ends else ""))
    os.makedirs(home + "/build/Bin", exist_ok=True)
    write(home + "/build/Bin/SessionManager", f'#!/bin/sh\necho started >> {log}\n')
    environment = os.environ | {"BUILD": home + "/build", "XDG_SESSION_ID": "4", "KDE_TIMEOUT": "1", "PATH": tools + ":" + os.environ["PATH"]}
    for name in ("WAYLAND_DISPLAY", "DISPLAY"):
        environment.pop(name, None)
    master, slave = pty.openpty()
    process = subprocess.Popen(["sh", run], env=environment, stdin=slave, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    os.write(master, answer.encode() + b"\n")
    process.wait(timeout=30)
    os.close(master)
    os.close(slave)
    with open(log) as file:
        return file.read().splitlines()


def main(run, programs, run_headless):
    with tempfile.TemporaryDirectory(prefix="Vitre32Session.") as home:
        os.mkdir(home + "/tools")
        calls = session(home, programs, run_headless,
                        "WAYLAND_DISPLAY=wayland-9\nQT_QPA_PLATFORM=$'wayland;xcb'\nXDG_CURRENT_DESKTOP=KDE\nPATH=/kept")
        check(any(c.startswith("desktop Vitre32  this") for c in calls), "without KWallet, programs use the Secret Service")
        updates = [c for c in calls if c.startswith("update ")]
        check(len(updates) == 2 and "XDG_CURRENT_DESKTOP" in updates[0], "the message bus learns the environment")
        check(updates and "XDG_CURRENT_DESKTOP=KDE" in updates[-1] and "WAYLAND_DISPLAY=wayland-9" in updates[-1]
              and "QT_QPA_PLATFORM=wayland;xcb" in updates[-1] and "PATH=/kept" not in updates[-1].split(), "the other desktop gets its own back")
        unset = [c for c in calls if "unset-environment" in c]
        check(len(unset) == 1 and "QT_QPA_PLATFORMTHEME" in unset[0] and "WAYLAND_DISPLAY" not in unset[0], "and nothing of ours stays")

        os.makedirs(home + "/data/kwalletd", exist_ok=True)
        open(home + "/data/kwalletd/kdewallet.kwl", "w").close()
        write(home + "/tools/kwalletd6", "#!/bin/sh\n")
        calls = session(home, programs, run_headless, "XDG_CURRENT_DESKTOP=Vitre32\nWAYLAND_DISPLAY=wayland-0")
        check("desktop Vitre32:KDE 6 " in calls, "with KWallet, they use that")
        check(not any("wayland-0" in c for c in calls), "what a crashed session left is not brought back")

        calls = run_sh(home, run, "y", True)
        check(any("org.kde.Shutdown.logout" in c for c in calls) and "loginctl activate 4" in calls and calls[-1] == "started", "Run.sh logs out of KDE when told to")
        calls = run_sh(home, run, "", True)
        check(not any("dbus-send" in c for c in calls) and calls[-1] == "started", "but not otherwise")
        calls = run_sh(home, run, "y", False)
        check("started" not in calls, "and waits if KDE does not end")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main(*(os.path.abspath(argument) for argument in sys.argv[1:4])))
