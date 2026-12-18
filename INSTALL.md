# Installation

Build with a C compiler, GNU make, Python 3, Bash and pkg-config.
GTK 3.22 or newer with X11, GModule, Xlib and Cairo with Xlib are required.
Use an EWMH-compatible window manager.

Configure detects libpulse-mainloop-glib automatically. Use `--sound` to
require it or `--no-sound` to omit the volume plugin. For audio at runtime,
start PulseAudio or pipewire-pulse in your desktop session.

## User install

```sh
./configure --prefix="$HOME/.local"
make
make install
"$HOME/.local/bin/fbpanel"
```

## System install

```sh
./configure --prefix=/usr/local
make
su -c 'make install'
```

The panel looks for profiles and images under the configured prefix.
GTK 3 also loads plugins there. Run `make install` after building.
For packaging, stage the files with `make install DESTDIR=/path/to/staging`.
