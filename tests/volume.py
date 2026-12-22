# SPDX-License-Identifier: GPL-2.0-only
"""Exercise the panel against a private PulseAudio server and two null sinks."""

from contextlib import contextmanager
import ctypes
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time

from smoke import private_display


LEFT_CLICK = 1
MIDDLE_CLICK = 2
SCROLL_UP = 4
SCROLL_DOWN = 5
BUTTON_CENTER = (16, 16)
SLIDER_POINT = (24, 85)
OUTSIDE_PANEL = (400, 400)
BUTTON_DELAY_MS = 50
INPUT_SETTLE_SEC = 0.3
PANEL_START_SEC = 1
OUTPUT_CHANGE_SEC = 0.4
RECONNECT_WAIT_SEC = 4.5
SERVER_POLL_SEC = 0.1
SERVER_ATTEMPTS = 50
EXIT_TIMEOUT_SEC = 5

PROFILE = """Global {
    edge = top
    allign = left
    widthtype = pixel
    width = 36
    height = 32
    roundcorners = false
}
Plugin {
    type = volume
    expand = true
}
"""


def click(env, button, point=BUTTON_CENTER):
    x, y = point
    x11 = ctypes.CDLL("libX11.so.6")
    xtest = ctypes.CDLL("libXtst.so.6")
    x11.XOpenDisplay.restype = ctypes.c_void_p
    display = ctypes.c_void_p(x11.XOpenDisplay(env["DISPLAY"].encode()))
    if not display:
        raise RuntimeError("Cannot open test display")
    try:
        xtest.XTestFakeMotionEvent(display, 0, x, y, 0)
        xtest.XTestFakeButtonEvent(display, button, 1, BUTTON_DELAY_MS)
        xtest.XTestFakeButtonEvent(display, button, 0, BUTTON_DELAY_MS)
        x11.XSync(display, 0)
        time.sleep(INPUT_SETTLE_SEC)
    finally:
        x11.XCloseDisplay(display)


def test_controls(binary, env, home):
    def pactl(*args):
        return subprocess.check_output(["pactl", "--server", env["PULSE_SERVER"], *args],
                                       text=True, env=env)

    def check(expected, command, sink):
        output = pactl(command, sink)
        if expected not in output:
            raise AssertionError(f"Expected {expected} in {output}")

    profiles = Path(env["XDG_CONFIG_HOME"]) / "fbpanel3"
    profiles.mkdir(parents=True)
    (profiles / "volume").write_text(PROFILE)
    panel = None
    try:
        with audio_server(home, env):
            pactl("set-default-sink", "first")
            pactl("set-sink-volume", "first", "40%")
            panel = subprocess.Popen([binary, "-p", "volume"], env=env)
            time.sleep(PANEL_START_SEC)
            click(env, SCROLL_UP)
            check(" 42%", "get-sink-volume", "first")
            for mute in ("yes", "no"):
                click(env, MIDDLE_CLICK)
                check(mute, "get-sink-mute", "first")
            pactl("set-sink-volume", "second", "61%")
            pactl("set-default-sink", "second")
            time.sleep(OUTPUT_CHANGE_SEC)
            click(env, SCROLL_DOWN)
            check(" 59%", "get-sink-volume", "second")
            click(env, LEFT_CLICK)
            click(env, LEFT_CLICK, SLIDER_POINT)
            if " 59%" in pactl("get-sink-volume", "second"):
                raise AssertionError("Slider did not change volume")
            click(env, LEFT_CLICK, OUTSIDE_PANEL)
            check(" 42%", "get-sink-volume", "first")
        with audio_server(home, env):
            pactl("set-default-sink", "first")
            pactl("set-sink-volume", "first", "35%")
            time.sleep(RECONNECT_WAIT_SEC)
            click(env, SCROLL_UP)
            check(" 37%", "get-sink-volume", "first")
        panel.send_signal(signal.SIGUSR1)
        time.sleep(PANEL_START_SEC)
        panel.send_signal(signal.SIGUSR2)
        if panel.wait(timeout=EXIT_TIMEOUT_SEC):
            raise RuntimeError(f"Panel exited with status {panel.returncode}")
    finally:
        if panel and panel.poll() is None:
            panel.kill()
            panel.wait()


@contextmanager
def audio_server(home, env):
    server = subprocess.Popen([
        "pulseaudio", "-n", "--daemonize=no", "--exit-idle-time=-1",
        "--use-pid-file=no", f"--log-target=file:{home}/log",
        "-L", f"module-native-protocol-unix socket={home}/audio",
        "-L", "module-null-sink sink_name=first",
        "-L", "module-null-sink sink_name=second"],
        env=dict(env, DBUS_SESSION_BUS_ADDRESS=f"unix:path={home}/bus"))
    try:
        for _ in range(SERVER_ATTEMPTS):
            if server.poll() is not None:
                raise RuntimeError((home / "log").read_text())
            ready = subprocess.run(["pactl", "--server", env["PULSE_SERVER"],
                                    "list", "short", "sinks"],
                                   capture_output=True, text=True, env=env)
            if "second" in ready.stdout:
                break
            time.sleep(SERVER_POLL_SEC)
        else:
            raise RuntimeError("Private PulseAudio server did not start")
        yield
    finally:
        server.terminate()
        server.wait()


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        with private_display(Path(tmp)) as env:
            test_controls(sys.argv[1] if len(sys.argv) > 1 else "build/bin/fbpanel", env, Path(tmp))
