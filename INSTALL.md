# Installation

Build with a GNU C17 compatible compiler, GNU make, Python 3 and pkg-config.
Install the development packages for the selected backends.
X11 builds need Xlib and Cairo with Xlib. Run them under an
EWMH-compatible window manager.

| Configure option | Required packages | Installed program |
| --- | --- | --- |
| `--gtk=auto` (default) | At least one usable GTK version below | All available panels |
| `--gtk=3` | gtk+-x11-3.0 >= 3.22 and gmodule-2.0 | fbpanel |
| `--gtk=4` | GTK >= 4.8 with X11 or Wayland | fbpanel4 |
| `--gtk=both` | Both sets | fbpanel and fbpanel4 |

Auto mode checks development packages with pkg-config. For example,
GTK 3 with X11 and GTK 4 with only Wayland can build together.
Explicit GTK versions and requested backends must be available.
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
./configure --prefix="$HOME/.local"
make
make install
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

## Gentoo

The local overlay in `packaging/gentoo` provides a snapshot and a live ebuild.
`1.0_pre20261222-r1` uses commit `c468ac6`. The live ebuild (`9999`) follows
the `master` branch. Both ebuilds require Python 3.13 or newer.
The commands are `fbpanel3` and `fbpanel4` so the original GTK 2 package can
keep its `fbpanel` command. Both panels use `~/.config/fbpanel3`.

Copy the overlay from the project directory as root. Repeat the copy
when the ebuild changes.

```sh
install -d /var/db/repos/fbpanel3p /etc/portage/repos.conf
cp -R packaging/gentoo/. /var/db/repos/fbpanel3p/
```

Create `/etc/portage/repos.conf/fbpanel3p.conf` with these settings.

```ini
[fbpanel3p]
location = /var/db/repos/fbpanel3p
auto-sync = no
```

On stable amd64, add `=x11-misc/fbpanel3p-1.0_pre20261222-r1 ~amd64` to
`/etc/portage/package.accept_keywords`. For the live ebuild, use
`=x11-misc/fbpanel3p-9999 **` instead. If the path is a directory,
use a file named `fbpanel3p` inside it.

The default build includes both panels. Choose GTK 3 for loadable
X11 plugins or GTK 4 for native Wayland support. GTK 4 also runs on X11.
The `X`, `wayland` and `pulseaudio` USE flags select the backends and
volume control.
On a Wayland-only system, disable `gtk3` because it requires X11.
To override the defaults, choose one line for `/etc/portage/package.use`.
The `pulseaudio` flag uses libpulse with PulseAudio or pipewire-pulse.

```text
x11-misc/fbpanel3p gtk3 gtk4 X wayland pulseaudio
x11-misc/fbpanel3p gtk3 -gtk4 X -wayland
x11-misc/fbpanel3p -gtk3 gtk4 -X wayland
```

```sh
emerge --ask --verbose x11-misc/fbpanel3p
```

## FreeBSD and NetBSD

Use GNU make (`gmake`) and put Python 3 and pkg-config on your path.
On NetBSD, include the X11 and compiler sets. Install GTK 3 and GTK 4
with the package manager so it sets up the image loaders and MIME database.

To build both X11 panels and check the CPU, memory and network counters,
run these commands from the source directory.

```sh
./configure --gtk=both --x11 --no-wayland --no-sound --prefix="$PWD/build"
gmake
gmake check-bsd
gmake install
```

The memory monitor counts free and inactive pages as available.
The network monitor selects the first active non-loopback interface
and falls back to `lo0`. Set `interface` in the profile to select another one.
Battery readings and the bundled `xlogout` script require Linux.

With NetBSD 10.2 and Xvfb, GTK 4 can print `Xlib: sequence lost` during
initialization. For a software-only test, run
`GDK_DISABLE=gl,vulkan GSK_RENDERER=cairo ./build/bin/fbpanel4`.
