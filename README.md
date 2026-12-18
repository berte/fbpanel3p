# fbpanel3+

fbpanel3+ is a lightweight desktop panel based on [fbpanel](https://github.com/aanatoly/fbpanel).
It includes a taskbar, application menu, launchers, system tray and clock.

GTK 3 supports X11. GTK 4 supports X11 and Wayland. Wayland requires a
compositor with layer shell, such as Sway. The taskbar and pager depend
on the window and workspace protocols the compositor provides.

## Build and run

See [INSTALL.md](INSTALL.md) for dependencies and build options.

```sh
./configure --gtk=both --prefix="$PWD/build"
make
make install
./build/bin/fbpanel4
```

Run `./build/bin/fbpanel` for GTK 3. Use `-C` to open settings.
Both versions use `~/.config/fbpanel3/default` by default. The optional
volume plugin works with PulseAudio and PipeWire through pipewire-pulse.

## Tests

The smoke test runs on Xvfb. The volume test needs a build with sound,
PulseAudio, pactl, libX11 and libXtst. The Wayland test uses Sway and foot.

```sh
python3 tests/smoke.py build/bin/fbpanel4
python3 tests/volume.py build/bin/fbpanel4
dbus-run-session -- tests/wayland.sh build/bin/fbpanel4
```
