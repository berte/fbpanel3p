# fbpanel3+

fbpanel3+ is a lightweight desktop panel based on [fbpanel](https://github.com/aanatoly/fbpanel).
It includes a taskbar, application menu, launchers, system tray and clock.

This branch builds the GTK 3 panel for X11. For GTK 4 and Wayland, see
[fbpanel-gtk4-dev](https://github.com/berte/fbpanel3p/tree/fbpanel-gtk4-dev).

## Build and run

See [INSTALL.md](INSTALL.md) for dependencies.

```sh
./configure --prefix="$PWD/build"
make
make install
./build/bin/fbpanel
```

Run `./build/bin/fbpanel -C` to open settings. The default profile is
`~/.config/fbpanel3/default`. The optional volume plugin works with
PulseAudio and PipeWire through pipewire-pulse.

## Tests

The smoke test runs on Xvfb. The volume test needs a build with sound,
PulseAudio, pactl, libX11 and libXtst.

```sh
python3 tests/smoke.py build/bin/fbpanel
python3 tests/volume.py build/bin/fbpanel
```
