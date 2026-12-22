# fbpanel3+

fbpanel3+ is a lightweight desktop panel based on [fbpanel](https://github.com/aanatoly/fbpanel).
It includes a taskbar, application menu, launchers, system tray and clock.

GTK 3 supports X11. GTK 4 supports X11 and Wayland. Wayland requires a
compositor with layer shell, such as Sway. The taskbar and pager depend
on the window and workspace protocols the compositor provides.

## Build and run

See [INSTALL.md](INSTALL.md) for dependencies and build options.

```sh
./configure --prefix="$PWD/build"
make
make install
```

By default, configure builds every panel supported by the installed
development packages. Run `./build/bin/fbpanel` for GTK 3 or
`./build/bin/fbpanel4` for GTK 4. Use `-C` to open settings.
Both versions use `~/.config/fbpanel3/default` by default. The optional
volume plugin works with PulseAudio and PipeWire through pipewire-pulse.

## Format command output

The genmon plugin accepts Pango markup in `TextFmt`. Use one `%s` for the
command output and `%%` for a percent sign. The panel escapes the output
and falls back to `TextSize` and `TextColor` if the format is missing
or invalid.

```text
Plugin {
    type = genmon
    config {
        Command = date +%R
        TextFmt = <b>%s</b>
    }
}
```

## Tests

The smoke test runs on Xvfb. The volume test needs a build with sound,
PulseAudio, pactl, libX11 and libXtst. The Wayland test uses Sway and foot.

```sh
python3 tests/configure.py
cc tests/genmon.c $(pkg-config --cflags --libs pango) -o build/test-genmon
./build/test-genmon
python3 tests/smoke.py build/bin/fbpanel4
python3 tests/volume.py build/bin/fbpanel4
dbus-run-session -- tests/wayland.sh build/bin/fbpanel4
```

## License

fbpanel3+ is distributed as a combined program under the
[GNU GPL version 2 only](LICENSE). Individual files retain their own
terms. See [LICENSING.md](LICENSING.md) for the upstream notices and
the terms covering third-party code.
