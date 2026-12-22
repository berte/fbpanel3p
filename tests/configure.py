# SPDX-License-Identifier: GPL-2.0-only
"""Check GTK selection with isolated pkg-config files."""

import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
X11 = {"x11": "1", "cairo-xlib": "1"}
GTK3 = {**X11, "gtk+-x11-3.0": "3.22", "gmodule-2.0": "2"}
GTK4 = {**X11, "gtk4-x11": "4.8"}
WAYLAND = {"gtk4-wayland": "4.8", "gtk4-layer-shell-0": "1",
           "wayland-client": "1", "wayland-scanner": "1"}
ALL = {**GTK3, **GTK4, **WAYLAND, "libpulse-mainloop-glib": "1"}


def check(packages, expected, *args):
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for name in (".config", "version"):
            (work / name).symlink_to(ROOT / name)
        for name, version in packages.items():
            (work / (name + ".pc")).write_text(
                f"Name: {name}\nDescription: test\nVersion: {version}\n")
        env = dict(os.environ, PKG_CONFIG_PATH="", PKG_CONFIG_LIBDIR=tmp)
        result = subprocess.run([ROOT / "configure", *args], cwd=work, env=env,
                                capture_output=True, text=True)
        if expected is None:
            assert result.returncode and not (work / "config.mk").exists(), args
            assert "Traceback" not in result.stderr, result.stderr
            return
        assert not result.returncode, result.stdout + result.stderr
        config = dict(line.split(" := ", 1) for line in
                      (work / "config.mk").read_text().splitlines() if " := " in line)
        features = ("X11", "GTK4_X11", "WAYLAND", "SOUND")
        actual = [config["GTK"]] + [key for key in features if key in config]
        assert actual == expected.split(), (args, actual, expected)


if __name__ == "__main__":
    check(GTK3, "3 X11")
    check(GTK4, "4 X11 GTK4_X11")
    check(WAYLAND, "4 WAYLAND")
    check({**GTK3, **WAYLAND}, "both X11 WAYLAND")
    check(ALL, "both X11 GTK4_X11 WAYLAND SOUND")
    check(ALL, "4 WAYLAND", "--gtk=auto", "--no-x11", "--no-sound")
    check(ALL, "both X11 GTK4_X11 SOUND", "--gtk=both", "--no-wayland")
    check(ALL, "3 X11 SOUND", "--gtk=3")
    check(ALL, "4 X11 GTK4_X11 WAYLAND SOUND", "--gtk=4")
    check({**GTK3, "gtk4-x11": "4.6"}, "3 X11")
    check({**GTK4, "gtk+-x11-3.0": "3.20", "gmodule-2.0": "2"}, "4 X11 GTK4_X11")
    for missing in WAYLAND:
        check({k: v for k, v in ALL.items() if k != missing}, "both X11 GTK4_X11 SOUND")
    check({}, None)
    check(GTK3, None, "--gtk=both")
    check(GTK3, None, "--wayland")
    check(GTK4, None, "--sound")
    check(WAYLAND, None, "--x11")
    check(ALL, None, "--no-x11", "--no-wayland")
