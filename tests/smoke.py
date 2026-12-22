# SPDX-License-Identifier: GPL-2.0-only
"""Run an installed fbpanel on a private X server."""

from contextlib import contextmanager
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time


PROFILE_SETTLE_SEC = 2
EXIT_TIMEOUT_SEC = 5
SCREEN_MODE = "1280x800x24"

EXTRA = """Global {
    edge = top
    height = 32
    widthtype = percent
    width = 90
    transparent = false
    roundcorners = false
}
Plugin {
    type = user
    config {
        icon = avatar-default
        item {
            name = test
            action = true
        }
    }
}
Plugin {
    type = deskno
}
Plugin {
    type = deskno2
}
Plugin {
    type = separator
}
Plugin {
    type = battery
}
Plugin {
    type = image
    config {
        image = @logo@
        tooltip = Logo
    }
}
Plugin {
    type = mem2
}
Plugin {
    type = genmon
    config {
        Command = printf 'A&B <C>'
        TextFmt = <b>%s</b> %%
    }
}
Plugin {
    type = genmon
    config {
        Command = printf Hello
    }
}
Plugin {
    type = tclock
    config {
        ClockFmt = <b>%H:%M:%S</b>
    }
}
Plugin {
    type = mem
    config {
        ShowSwap = true
    }
}
"""


def check_panel(binary, env, *args):
    panel = subprocess.Popen([binary, *args], env=env)
    try:
        for sig in (signal.SIGUSR1, signal.SIGUSR2):
            time.sleep(PROFILE_SETTLE_SEC)
            if panel.poll() is not None:
                raise RuntimeError(f"Panel exited early with status {panel.returncode}")
            panel.send_signal(sig)
        if panel.wait(timeout=EXIT_TIMEOUT_SEC):
            raise RuntimeError(f"Panel exited with status {panel.returncode}")
    finally:
        if panel.poll() is None:
            panel.kill()
            panel.wait()


@contextmanager
def private_display(home):
    config = home / "config"
    (home / "run").mkdir(mode=0o700)
    env = dict(os.environ, HOME=str(home), XDG_CONFIG_HOME=str(config),
               G_DEBUG="fatal-warnings", NO_AT_BRIDGE="1", GTK_A11Y="none",
               GSK_RENDERER="cairo", GDK_BACKEND="x11", LC_ALL="C",
               XDG_RUNTIME_DIR=str(home / "run"), PULSE_SERVER=f"unix:{home}/audio")
    server = subprocess.Popen(
        ["Xvfb", "-displayfd", "1", "-screen", "0", SCREEN_MODE, "-nolisten", "tcp"],
        stdout=subprocess.PIPE, text=True)
    try:
        display = int(server.stdout.readline())
        env["DISPLAY"] = f":{display}"
        yield env
    finally:
        server.terminate()
        server.wait()


def smoke(binary, home):
    with private_display(home) as env:
        config = Path(env["XDG_CONFIG_HOME"])
        check_panel(binary, env, "--configure")
        profiles = config / "fbpanel3"
        default = (profiles / "default").read_text()
        (profiles / "left").write_text(default.replace("edge = bottom", "edge = left"))
        check_panel(binary, env, "--profile", "left")
        check_panel(binary, env, "--profile", "pager")
        (profiles / "seconds").write_text(default.replace("ShowSeconds = false", "ShowSeconds = true"))
        check_panel(binary, env, "--profile", "seconds")
        (profiles / "left-seconds").write_text(
            (profiles / "seconds").read_text().replace("edge = bottom", "edge = left"))
        check_panel(binary, env, "--profile", "left-seconds")
        logo = Path(binary).resolve().parents[1] / "share/fbpanel3/images/logo.png"
        (profiles / "extra").write_text(EXTRA.replace("@logo@", str(logo)))
        check_panel(binary, env, "--profile", "extra")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        smoke(sys.argv[1] if len(sys.argv) > 1 else "build/bin/fbpanel", Path(tmp))
