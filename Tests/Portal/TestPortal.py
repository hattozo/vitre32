#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Shares the screen and a window the way a browser does: through the real
xdg-desktop-portal and PipeWire, with GStreamer as the receiver.

    TestPortal.py path/to/Build/Bin path/to/RunHeadless.sh

Everything runs in a private directory, on a message bus of its own, and
without access to sound cards and cameras. Exits with 77 if something that it
needs is not installed.
"""
import os
import shutil
import subprocess
import sys
import tempfile
import time

SKIP = 77


def outer(programs, run_headless):
    needed = ["dbus-run-session", "pipewire", "wireplumber"]
    if any(not shutil.which(name) for name in needed) or not os.path.exists(programs + "/Portal"):
        return SKIP
    with tempfile.TemporaryDirectory(prefix="Vitre32Portal.") as home:
        for name in ("run", "config/wireplumber/wireplumber.conf.d", "data"):
            os.makedirs(f"{home}/{name}", 0o700)
        with open(f"{home}/config/wireplumber/wireplumber.conf.d/no-hardware.conf", "w") as file:
            file.write("wireplumber.profiles = { main = { hardware.audio = disabled, hardware.bluetooth = disabled, "
                       "hardware.video-capture = disabled } }\n")
        environment = os.environ | {
            "HOME": home, "XDG_RUNTIME_DIR": home + "/run", "XDG_CONFIG_HOME": home + "/config", "XDG_DATA_HOME": home + "/data",
            "XDG_CURRENT_DESKTOP": "Vitre32", "TMPDIR": home, "GIO_USE_VFS": "local", "GSETTINGS_BACKEND": "memory",
            "XDG_DATA_DIRS": programs + "/../Share:" + os.environ.get("XDG_DATA_DIRS", "/usr/local/share:/usr/share"),
        }
        for name in ("WAYLAND_DISPLAY", "DISPLAY", "DBUS_SESSION_BUS_ADDRESS", "PIPEWIRE_REMOTE", "VITRE_NESTED"):
            environment.pop(name, None)
        # RunHeadless.sh makes another runtime directory, so everything that
        # needs one is started inside of it.
        return subprocess.run([run_headless, programs + "/WindowServer", "dbus-run-session", "--", sys.executable, __file__, "--inner", programs],
                              env=environment | {"XDG_CONFIG_HOME": home + "/config"}, timeout=80).returncode


def inner(programs):
    try:
        import gi
        gi.require_version("Gst", "1.0")
        from gi.repository import Gio, GLib, Gst
        Gst.init(None)
        if not Gst.ElementFactory.find("pipewiresrc"):
            return SKIP
    except (ImportError, ValueError):
        return SKIP

    # RunHeadless.sh replaced this one.
    os.environ["XDG_CONFIG_HOME"] = os.environ["HOME"] + "/config"
    subprocess.run(["dbus-update-activation-environment", "--all"], check=True)
    children = [subprocess.Popen(command) for command in (["pipewire"], ["wireplumber"])]
    # Another desktop was there first, and its portal looks for that one's
    # programs.
    subprocess.run(["dbus-update-activation-environment", "XDG_CURRENT_DESKTOP=Other"], check=True)
    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    bus.call_sync("org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop", "org.freedesktop.DBus.Peer", "Ping", None, None, 0, 20000)
    owner = lambda: bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
                                  GLib.Variant("(s)", ("org.freedesktop.portal.Desktop",)), None, 0, -1).unpack()[0]
    print("ok   " if owner() else "FAIL ", "another portal runs first", flush=True)
    subprocess.run(["dbus-update-activation-environment", "XDG_CURRENT_DESKTOP=Vitre32:KDE"], check=True)
    children += [subprocess.Popen(command) for command in ([programs + "/Portal", "--take-over"], [programs + "/Gallery"])]
    failures = []

    def check(condition, text):
        print("ok   " if condition else "FAIL ", text, flush=True)
        if not condition:
            failures.append(text)

    bus = Gio.bus_get_sync(Gio.BusType.SESSION)
    portal = "org.freedesktop.portal.Desktop"
    path = "/org/freedesktop/portal/desktop"
    interface = "org.freedesktop.portal.ScreenCast"
    context = GLib.MainContext.default()
    counter = iter(range(1000))

    def wait_for(condition, seconds=10):
        end = time.monotonic() + seconds
        while not condition() and time.monotonic() < end:
            context.iteration(False)
            time.sleep(0.005)
        return condition()

    def request(method, arguments, options, meanwhile=None, interface=interface):
        """Calls the portal and returns the response, which comes as a signal."""
        token = f"t{next(counter)}"
        sender = bus.get_unique_name()[1:].replace(".", "_")
        answer = []
        subscription = bus.signal_subscribe(portal, "org.freedesktop.portal.Request", "Response", f"{path}/request/{sender}/{token}",
                                            None, Gio.DBusSignalFlags.NONE, lambda *a: answer.append(a[5].unpack()))
        options = options | {"handle_token": GLib.Variant("s", token)}
        types = {"CreateSession": "(a{sv})", "SelectSources": "(oa{sv})", "Start": "(osa{sv})",
                 "BindShortcuts": "(oa(sa{sv})sa{sv})"}[method]
        bus.call_sync(portal, path, interface, method, GLib.Variant(types, (*arguments, options)), None, 0, 20000)
        if meanwhile:
            wait_for(lambda: False, 1.5)
            meanwhile()
        wait_for(lambda: answer)
        bus.signal_unsubscribe(subscription)
        return answer[0] if answer else (None, {})

    def owned(name):
        return bus.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner",
                             GLib.Variant("(s)", (name,)), None, 0, -1).unpack()[0]

    def click(*points):
        file = os.environ["HOME"] + f"/shot{next(counter)}.ppm"
        subprocess.run([programs + "/Screenshot", file, *map(str, points)], check=True)
        if directory := os.environ.get("VITRE_TEST_KEEP"):
            shutil.copy(file, directory)

    def share(types, clicks, cursor=1):
        response, results = request("CreateSession", (), {"session_handle_token": GLib.Variant("s", f"s{next(counter)}")})
        assert response == 0, "no session"
        session = results["session_handle"]
        request("SelectSources", (session,), {"types": GLib.Variant("u", types), "cursor_mode": GLib.Variant("u", cursor)})
        response, results = request("Start", (session, ""), {}, lambda: click(*clicks))
        return session, response, results.get("streams", [])

    def receive(session, node, frames=1, on_card=False):
        """Returns width, height and the RGB pixels of the last of some frames.
        They can stay in the memory of the graphics card until the end."""
        reply, files = bus.call_with_unix_fd_list_sync(portal, path, interface, "OpenPipeWireRemote",
                                                       GLib.Variant("(oa{sv})", (session, {})), None, 0, -1, None)
        card = "video/x-raw(memory:DMABuf),format=DMA_DRM ! glupload ! glcolorconvert ! gldownload ! "
        pipeline = Gst.parse_launch(f"pipewiresrc fd={files.get(reply.unpack()[0])} path={node} ! {card if on_card else ''}videoconvert ! "
                                    "video/x-raw,format=RGB ! appsink name=sink sync=false max-buffers=1 drop=true")
        pipeline.set_state(Gst.State.PLAYING)
        sink = pipeline.get_by_name("sink")
        image = None
        for _ in range(frames):
            samples = []
            wait_for(lambda: samples or (sample := sink.emit("try-pull-sample", 10000000)) and samples.append(sample))
            if not samples:
                break
            caps = samples[0].get_caps().get_structure(0)
            buffer = samples[0].get_buffer()
            image = caps.get_value("width"), caps.get_value("height"), buffer.extract_dup(0, buffer.get_size())
        return pipeline, image

    def pixel(image, x, y):
        stride = (image[0] * 3 + 3) & ~3
        return image[2][y * stride + x * 3 : y * stride + x * 3 + 3].hex()

    try:
        check(wait_for(lambda: owned("org.freedesktop.impl.portal.desktop.vitre32")), "the backend starts")
        check(wait_for(lambda: not owned(portal)), "and ends the other portal")
        # The portal only offers some things to programs with a name. Others get it
        # from the desktop that starts them.
        bus.call_sync(portal, path, "org.freedesktop.host.portal.Registry", "Register",
                      GLib.Variant("(sa{sv})", ("org.vitre32.Calculator", {})), None, 0, 20000)
        available = bus.call_sync(portal, path, "org.freedesktop.DBus.Properties", "Get",
                                  GLib.Variant("(ss)", (interface, "AvailableSourceTypes")), None, 0, 20000).unpack()[0]
        check(available == 3, "xdg-desktop-portal finds it")

        # The dialog is centered, and the screen is the first item.
        row, share_button, cancel = (556, 271), (709, 487), (791, 487)
        session, response, streams = share(3, [*row, *share_button])
        check(response == 0 and len(streams) == 1, "a screen can be chosen")
        if streams:
            node, properties = streams[0]
            check(properties.get("source_type") == 1 and properties.get("size") == (1280, 720), "it is described")
            pipeline, image = receive(session, node)
            check(image is not None and image[:2] == (1280, 720), "its image arrives")
            if image:
                check(pixel(image, 5, 5) == "3a6ea5", "with the right colors")
            if os.environ.get("VITRE_TEST_RENDERER") == "gles2" and Gst.ElementFactory.find("glupload"):
                pipeline.set_state(Gst.State.NULL)
                pipeline, image = receive(session, node, 3, on_card=True)
                check(image is not None and image[:2] == (1280, 720) and pixel(image, 5, 5) == "3a6ea5", "also without leaving the graphics card")
            closed = []
            bus.signal_subscribe(portal, "org.freedesktop.portal.Session", "Closed", session, None, 0, lambda *a: closed.append(1))
            bus.call_sync(portal, session, "org.freedesktop.portal.Session", "Close", None, None, 0, -1)
            pipeline.set_state(Gst.State.NULL)

        session, response, streams = share(2, [*row, *share_button])
        check(response == 0 and len(streams) == 1 and streams[0][1].get("source_type") == 2, "a window can be chosen")
        if streams:
            pipeline, image = receive(session, streams[0][0])
            check(image is not None and 0 < image[0] < 1280, "its image arrives alone")
            closed = []
            bus.signal_subscribe(portal, "org.freedesktop.portal.Session", "Closed", session, None, 0, lambda *a: closed.append(1))
            children.pop().terminate()
            check(wait_for(lambda: closed), "closing the window ends it")
            pipeline.set_state(Gst.State.NULL)

        session, response, streams = share(1, [*cancel])
        check(response == 1 and not streams, "the user can refuse")

        shortcuts = "org.freedesktop.portal.GlobalShortcuts"
        events = []
        for name in ("Activated", "Deactivated"):
            bus.signal_subscribe(portal, shortcuts, name, path, None, 0, lambda *a: events.append((a[4], a[5].unpack()[1])))

        def press(*codes):
            subprocess.run([programs + "/Screenshot", os.environ["HOME"] + "/keys.ppm", "--press", *map(str, codes)], check=True)

        def bind(description, meanwhile, key="CTRL+F9", name="mute"):
            response, results = request("CreateSession", (), {"session_handle_token": GLib.Variant("s", f"s{next(counter)}")}, None, shortcuts)
            assert response == 0, "no session for shortcuts"
            wanted = [(name, {"description": GLib.Variant("s", description), "preferred_trigger": GLib.Variant("s", key)})]
            return request("BindShortcuts", (results["session_handle"], wanted, ""), {}, meanwhile, shortcuts)

        # The button that allows it has the focus.
        response, results = bind("Toggle mute", lambda: press(28))
        check(response == 0 and results["shortcuts"][0][1]["trigger_description"] == "Ctrl+F9", "a program can have a global shortcut")
        press(29, 67)
        check(wait_for(lambda: len(events) == 2) and events == [("Activated", "mute"), ("Deactivated", "mute")], "and hears when it is pressed")
        events.clear()
        press(67)
        wait_for(lambda: False, 0.3)
        check(not events, "but only with the modifier")
        response, _ = bind("Toggle mute", None)
        check(response == 0, "it is not asked for again")

        # One key alone, as people have it for talking
        events.clear()
        response, results = bind("Push to talk", lambda: press(28), "Insert", "talk")
        check(response == 0 and results["shortcuts"][0][1]["trigger_description"] == "Insert", "a shortcut can be a single key")
        press(110)
        check(wait_for(lambda: len(events) == 2) and events == [("Activated", "talk"), ("Deactivated", "talk")], "and works as well")

        # Which program opens a file: the first choice has the focus.
        def choose(*codes):
            answers = []
            bus.call("org.freedesktop.impl.portal.desktop.vitre32", path, "org.freedesktop.impl.portal.AppChooser", "ChooseApplication",
                     GLib.Variant("(ossasa{sv})", (f"/org/freedesktop/portal/desktop/request/test/c{next(counter)}", "", "",
                                                   ["org.vitre32.Calculator", "not.installed", "org.vitre32.ImageViewer"],
                                                   {"filename": GLib.Variant("s", "a.png"), "last_choice": GLib.Variant("s", "org.vitre32.ImageViewer")})),
                     None, 0, 10000, None, lambda b, r: answers.append(b.call_finish(r).unpack()))
            wait_for(lambda: False, 0.7)
            press(*codes)
            wait_for(lambda: answers)
            return answers[0]

        check(choose(28) == (0, {"choice": "org.vitre32.ImageViewer"}), "the program chosen last time is offered first")
        check(choose(1) == (1, {}), "choosing a program can be cancelled")

        # Files, as GTK programs and browsers ask for them
        def ask_for_file(method, options, *codes):
            answers = []
            bus.call("org.freedesktop.impl.portal.desktop.vitre32", path, "org.freedesktop.impl.portal.FileChooser", method,
                     GLib.Variant("(osssa{sv})", (f"/org/freedesktop/portal/desktop/request/test/f{next(counter)}", "", "", "Files", options)),
                     None, 0, 15000, None, lambda b, r: answers.append(b.call_finish(r).unpack()))
            wait_for(lambda: False, 1)
            press(*codes)
            wait_for(lambda: answers)
            return answers[0]

        folder = os.environ["HOME"] + "/files"
        os.makedirs(folder)
        with open(folder + "/a b.txt", "w") as file:
            file.write("x")
        folder_bytes = GLib.Variant("ay", folder.encode() + b"\0")
        filters = [("Texts", [(0, "*.txt")]), ("Pictures", [(1, "image/*")])]
        response, results = ask_for_file("SaveFile", {
            "current_folder": folder_bytes, "current_name": GLib.Variant("s", "c d.txt"), "filters": GLib.Variant("a(sa(us))", filters),
            "current_filter": GLib.Variant("(sa(us))", filters[1]), "choices": GLib.Variant("a(ssa(ss)s)", [("ro", "Read only", [], "true"), ("enc", "Encoding", [("u", "UTF-8"), ("l", "Latin")], "l")])}, 28)
        check(response == 0 and results["uris"] == [f"file://{folder}/c%20d.txt"], "a program can save a file")
        check(results.get("current_filter") == filters[1] and dict(results.get("choices", [])) == {"ro": "true", "enc": "l"}, "and hears about the filter and its own options")
        response, results = ask_for_file("OpenFile", {"current_file": GLib.Variant("ay", (folder + "/a b.txt").encode() + b"\0")}, 28)
        check(response == 0 and results["uris"] == [f"file://{folder}/a%20b.txt"], "a program can open a file")
        check(ask_for_file("OpenFile", {}, 1) == (1, {}), "choosing a file can be cancelled")
        check(children[2].poll() is None, "the backend survives")
    finally:
        for child in children:
            child.terminate()
        for child in children:
            child.wait()
    return 1 if failures else 0


if __name__ == "__main__":
    if sys.argv[1] == "--inner":
        sys.exit(inner(*sys.argv[2:]))
    sys.exit(outer(os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2])))
