#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Asks for a password as polkit does, on a system bus of its own, and types it.

    TestPolkitAgent.py path/to/Build/Bin path/to/RunHeadless.sh

Neither the real polkit nor PAM has a part in it: this script pretends to be the
one, and a helper that only knows the password "a" to be the other. Exits with 77
if something that it needs is not installed. VITRE_TEST_PICTURES=directory keeps
pictures of what the user would see.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time

SKIP = 77
KEY_A, KEY_B, KEY_ENTER, KEY_ESCAPE = "30", "48", "28", "1"
AGENT = "org.freedesktop.PolicyKit1.AuthenticationAgent"

HELPER = r"""#!/bin/sh
read -r cookie
echo "$1 $cookie" >> "$HELPER_LOG"
[ "$cookie" = broken ] && { echo FAILURE; exit 1; }
[ "$cookie" = finger ] && { echo 'PAM_TEXT_INFO Place your finger\040on the reader'; sleep 0.3; echo SUCCESS; exit 0; }
echo "PAM_PROMPT_ECHO_OFF Password: "
read -r password || exit 1
[ "$password" = a ] || { echo "FAILURE"; exit 1; }
if [ "$cookie" = code ]; then
    echo "PAM_PROMPT_ECHO_ON Code: "
    read -r code
    [ "$code" = b ] || { echo FAILURE; exit 1; }
fi
echo SUCCESS
"""


def outer(programs, run_headless):
    if any(not shutil.which(name) for name in ("dbus-daemon", "dbus-run-session")):
        return SKIP
    with tempfile.TemporaryDirectory(prefix="Vitre32Polkit.") as home:
        helper = home + "/helper"
        with open(helper, "w") as file:
            file.write(HELPER)
        os.chmod(helper, 0o755)
        for name in ("config", "data"):
            os.makedirs(f"{home}/{name}", 0o700)
        bus = subprocess.Popen(["dbus-daemon", "--session", "--nofork", "--address=unix:path=" + home + "/system"], stderr=subprocess.DEVNULL)
        try:
            for _ in range(100):
                if os.path.exists(home + "/system"):
                    break
                time.sleep(0.05)
            environment = os.environ | {
                "DBUS_SYSTEM_BUS_ADDRESS": "unix:path=" + home + "/system", "XDG_SESSION_ID": "test-7",
                "VITRE_TEST_POLKIT_HELPER": helper, "HELPER_LOG": home + "/log", "HOME": home,
                "QT_QPA_PLATFORM": "wayland", "TMPDIR": home, "LC_ALL": "C.UTF-8",
            }
            environment.setdefault("XDG_DATA_HOME", home + "/data")
            for name in ("WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS"):
                environment.pop(name, None)
            return subprocess.run([run_headless, programs + "/WindowServer", "dbus-run-session", "--", sys.executable, __file__, "--inner", programs],
                                  env=environment, timeout=80).returncode
        finally:
            bus.kill()
            bus.wait()


def inner(programs):
    try:
        from gi.repository import Gio, GLib
    except ImportError:
        return SKIP
    context = GLib.MainContext.default()
    system = Gio.bus_get_sync(Gio.BusType.SYSTEM)
    registered = []

    def called(_connection, _sender, _path, _interface, method, parameters, invocation):
        registered.append((method, parameters.unpack(), invocation.get_sender()))
        invocation.return_value(None)

    node = Gio.DBusNodeInfo.new_for_xml(
        "<node><interface name='org.freedesktop.PolicyKit1.Authority'><method name='RegisterAuthenticationAgent'>"
        "<arg type='(sa{sv})' direction='in'/><arg type='s' direction='in'/><arg type='s' direction='in'/></method></interface></node>")
    system.register_object("/org/freedesktop/PolicyKit1/Authority", node.interfaces[0], called, None, None)
    system.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
                     GLib.Variant("(su)", ("org.freedesktop.PolicyKit1", 4)), None, 0, -1)

    def wait(condition, what, seconds=10):
        end = time.monotonic() + seconds
        while not condition():
            context.iteration(False)
            if time.monotonic() > end:
                raise AssertionError("waited too long for " + what)
            time.sleep(0.01)

    def press(*keys):
        for key in keys:
            subprocess.run([programs + "/Screenshot", os.environ["HOME"] + "/picture.ppm", "--press", key], check=True)

    def picture(name):
        directory = os.environ.get("VITRE_TEST_PICTURES")
        if directory:
            time.sleep(0.3)
            subprocess.run([programs + "/Screenshot", f"{directory}/{name}.ppm"], check=True)

    def begin(cookie, users=None, details=None, bus=system, message="Authentication is required to change the clock", icon=""):
        _, (_, _, path), sender = registered[0]
        users = users or [os.getuid()]
        answer = []
        identities = [("unix-user", {"uid": GLib.Variant("u", uid)}) for uid in users]
        details = details or {"polkit.subject-pid": str(os.getpid()), "polkit.caller-pid": "1"}

        def done(connection, result):
            try:
                connection.call_finish(result)
                answer.append("allowed")
            except GLib.Error as error:
                answer.append(Gio.DBusError.get_remote_error(error))

        bus.call(sender, path, AGENT, "BeginAuthentication",
                 GLib.Variant("(sssa{ss}sa(sa{sv}))", ("org.vitre32.test", message, icon, details, cookie, identities)),
                 None, 0, GLib.MAXINT, None, done)
        return answer

    def tries():
        try:
            with open(os.environ["HELPER_LOG"]) as file:
                return file.read().split("\n")[:-1]
        except FileNotFoundError:
            return []

    def asked(count):
        wait(lambda: len(tries()) >= count, "the helper")
        time.sleep(0.5)  # until the window has the keyboard

    desktop = subprocess.Popen(["sh", "-c", "\"$0/Taskbar\" & exec \"$0/Desktop\"", programs]) if os.environ.get("VITRE_TEST_PICTURES") else None
    agent = subprocess.Popen([programs + "/PolkitAgent"])
    try:
        wait(lambda: registered, "the agent")
        method, (subject, _, _), _ = registered[0]
        assert method == "RegisterAuthenticationAgent" and subject == ("unix-session", {"session-id": "test-7"}), registered

        # The right password
        answer = begin("one")
        asked(1)
        picture("password")
        press(KEY_A)
        picture("typed")
        assert not answer
        press(KEY_ENTER)
        wait(lambda: answer, "an answer")
        assert answer == ["allowed"], answer

        # A wrong one, then the right one
        answer = begin("two", details={"program": "/usr/bin/true", "command_line": "/usr/bin/true --all"})
        asked(2)
        press(KEY_B, KEY_ENTER)
        asked(3)
        picture("wrong")
        assert not answer
        press(KEY_A, KEY_ENTER)
        wait(lambda: answer, "an answer")
        assert answer == ["allowed"], answer

        # Three wrong ones are enough.
        answer = begin("three")
        for count in (4, 5, 6):
            asked(count)
            press(KEY_B, KEY_ENTER)
        wait(lambda: answer, "an answer")
        assert answer == ["org.freedesktop.PolicyKit1.Error.Failed"], answer
        assert len(tries()) == 6, tries()

        # The user doesn't want to. The second question comes after the first.
        first = begin("four")
        second = begin("five")
        asked(7)
        assert len(tries()) == 7, tries()
        press(KEY_ESCAPE)
        wait(lambda: first, "an answer")
        assert first == ["org.freedesktop.PolicyKit1.Error.Cancelled"], first
        asked(8)
        assert tries()[-1].endswith(" five") and not second

        # polkit doesn't want to know any more.
        system.call_sync(registered[0][2], registered[0][1][2], AGENT, "CancelAuthentication", GLib.Variant("(s)", ("five",)), None, 0, 5000)
        wait(lambda: second, "an answer")
        assert second == ["org.freedesktop.PolicyKit1.Error.Cancelled"], second

        # More than the password, a finger, and a helper that does not work
        answer = begin("code")
        asked(9)
        press(KEY_A, KEY_ENTER)
        time.sleep(0.3)
        picture("code")
        press(KEY_B, KEY_ENTER)
        wait(lambda: answer, "an answer")
        assert answer == ["allowed"], answer
        answer = begin("finger")
        wait(lambda: answer, "an answer")
        assert answer == ["allowed"], answer
        answer = begin("broken")
        wait(lambda: answer, "an answer")
        assert answer == ["org.freedesktop.PolicyKit1.Error.Failed"], answer

        # Somebody else, who is not polkit, gets nowhere.
        other = Gio.DBusConnection.new_for_address_sync(os.environ["DBUS_SYSTEM_BUS_ADDRESS"], Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
        before = len(tries())
        answer = begin("evil", bus=other)
        wait(lambda: answer, "an answer")
        assert answer == ["org.freedesktop.DBus.Error.AccessDenied"], answer
        assert len(tries()) == before

        if os.environ.get("VITRE_TEST_PICTURES"):
            for name, details in {"system": {"program": "/usr/bin/true", "command_line": "/usr/bin/true --all"}, "unidentified": {"program": os.environ["VITRE_TEST_POLKIT_HELPER"]}}.items():
                before = len(tries())
                answer = begin(name, users=[os.getuid(), 0], details=details, message="Authentication is needed to run a program as the super user")
                asked(before + 1)
                picture(name)
                press(KEY_ESCAPE)
                wait(lambda: answer, "an answer")
        assert agent.poll() is None
    finally:
        agent.terminate()
        agent.wait()
        if desktop:
            desktop.terminate()
            desktop.wait()
    return 0


if __name__ == "__main__":
    sys.exit(inner(sys.argv[2]) if sys.argv[1] == "--inner" else outer(sys.argv[1], sys.argv[2]))
