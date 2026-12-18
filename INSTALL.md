# Installation

Build with a C compiler, GNU make, Python 3, Bash and pkg-config.
Install the development packages for the selected backends.
X11 builds need Xlib and Cairo with Xlib. Run them under an
EWMH-compatible window manager.

| Configure option | Required packages | Installed program |
| --- | --- | --- |
| `--gtk=3` (default) | gtk+-x11-3.0 >= 3.22 and gmodule-2.0 | fbpanel |
| `--gtk=4` | GTK >= 4.8 with X11 or Wayland | fbpanel4 |
| `--gtk=both` | Both sets | fbpanel and fbpanel4 |

GTK 4 detects the X11 and Wayland backends at configure time.
For native Wayland, install gtk4-wayland, gtk4-layer-shell-0, wayland-client
and wayland-scanner. The protocol XML files are included in the source tree.
Run the panel under a compositor that supports wlr-layer-shell.

Use `--gtk=4 --wayland --no-x11` for a Wayland-only build or
`--gtk=both --x11 --wayland` to require both backends. GTK 3 requires X11.
Use `--no-wayland` to disable the Wayland backend.

Configure detects libpulse-mainloop-glib automatically. Use `--sound` to
require it or `--no-sound` to omit the volume plugin. For audio at runtime,
start PulseAudio or pipewire-pulse in your desktop session.

## User install

```sh
./configure --gtk=both --prefix="$HOME/.local"
make
make install
"$HOME/.local/bin/fbpanel4"
```

## System install

```sh
./configure --gtk=both --prefix=/usr/local
make
su -c 'make install'
```

The panel looks for profiles and images under the configured prefix.
GTK 3 also loads plugins there. Run `make install` after building.
For packaging, stage the files with `make install DESTDIR=/path/to/staging`.
