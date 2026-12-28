#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause
"""Starts and ends a session, and checks that both can be heard to the end.

    TestSounds.py BINARIES RUN_HEADLESS LOG_OUT
"""
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
import time

binaries, run_headless, log_out = sys.argv[1:]
with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as name:  # a program that is ending may still write there
    directory = pathlib.Path(name)
    artwork = directory / "data/Vitre32/Windows/2000"
    (artwork / "Sounds").mkdir(parents=True)
    (artwork / "SoundSchemes").mkdir()
    (artwork / "Manifest.ini").write_text("[Import]\nEdition=2000\n")
    (artwork / "SoundSchemes/Windows Default.ini").write_text("[Sounds]\nSystemStart=on.wav\nSystemExit=off.wav\n")
    for sound in "on.wav", "off.wav":  # two seconds
        header = b"RIFF\0\0\0\0WAVEfmt " + struct.pack("<IHHIIHH", 16, 1, 1, 8000, 8000, 1, 8)
        (artwork / "Sounds" / sound).write_bytes(header.ljust(16000, b"\0"))
    # Stands in for the player, which must not be heard here.
    (directory / "bin").mkdir()
    player = directory / "bin/pw-play"
    player.write_text('#!/bin/sh\nfor file; do :; done\necho "$file" >> "$TEST_DIRECTORY/played"\n')
    player.chmod(0o755)
    # The sound card, which the session waits for
    card = directory / "bin/wpctl"
    card.write_text("#!/bin/sh\necho 'node.name = \"card\"'\n")
    card.chmod(0o755)
    environment = dict(os.environ, HOME=name, TEST_DIRECTORY=name, XDG_DATA_HOME=str(directory / "data"), VITRE_NO_SOUNDS="", VITRE_NESTED="1",
                       PATH=f"{directory / 'bin'}:{os.environ['PATH']}")
    script = (f'"{binaries}/SessionManager" --components & '
              'i=0; while [ $i -lt 100 ] && ! grep -q on.wav "$TEST_DIRECTORY/played"; do sleep 0.1; i=$((i+1)); done; '
              f'sleep 1; touch "$TEST_DIRECTORY/leaving"; "{log_out}"; wait')
    subprocess.run(["dbus-run-session", "--", run_headless, f"{binaries}/WindowServer", "sh", "-c", script], env=environment, timeout=50,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    took = time.time() - (directory / "leaving").stat().st_mtime
    played = [pathlib.Path(line).name for line in (directory / "played").read_text().splitlines()]
    print("Played", played, "and left after", round(took, 1), "seconds")
    sys.exit(0 if played == ["on.wav", "off.wav"] and 2 <= took < 8 else 1)
