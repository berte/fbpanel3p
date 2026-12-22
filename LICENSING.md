# Licensing fbpanel3+

The GTK 3 and GTK 4 panels are each distributed under the GNU
General Public License version 2 only (`GPL-2.0-only`). See [LICENSE](LICENSE).
The same terms apply to original additions to this fork unless a file
says otherwise. Keep the existing notices when redistributing the code.

## Inherited code

The fork retains the original [COPYING](COPYING) notice from Anatoly
Asviyan and Peter Zelezny. Its wording differs from the standard MIT
text. It does not override the terms in individual files.

| Files | Terms in the source |
| --- | --- |
| `plugins/genmon/genmon.c`, `plugins/mem2/mem2.c` | GPL version 2, with no later version stated |
| `plugins/chart/chart.c`, `plugins/pager/pager.c`, `plugins/systray/fixedtip.[ch]` | GPL version 2 or later |
| `panel/bg.[ch]`, `panel/ev.[ch]`, `panel/gtkbar.[ch]`, `panel/gtkbgbox.[ch]`, `plugins/systray/eggtraymanager.[ch]` | [LGPL version 2 or later](LICENSES/LGPL-2.0-or-later.txt) |

The two GPL version 2 plugins explain the choice of version 2 for the
combined program. The other files keep any permission to use a later
version. An inherited file without a license header may still contain
third-party code.

The Wayland protocol definitions carry their own notices. Wayland
builds install [toplevel.xml](gtk4/protocol/toplevel.xml) and
[workspace.xml](gtk4/protocol/workspace.xml) with these terms intact.

## GNOME code

The tray plugin uses code from the notification area in
[GNOME Panel](https://download.gnome.org/sources/gnome-panel/2.6/).
The notification callbacks in `plugins/systray/main.c` were adapted
from Red Hat's 2002 code under GPL version 2 or later. The tray manager
and tooltip files retain their own notices. GLib now handles signal
marshalling.

Earlier versions of the taskbar used window icon helpers from
[libwnck](https://download.gnome.org/sources/libwnck/2.6/), copyright
2001 Havoc Pennington, under LGPL version 2 or later. The GTK 3 port
removed those helpers. See [CREDITS](CREDITS).

## Battery icons

Both panels request icons from the user's theme. This tree no longer
ships the RocketDock images used by earlier releases. Their archive
mentions personal use and gives no explicit redistribution permission.

## Upstream history

[Upstream issue 65](https://github.com/aanatoly/fbpanel/issues/65)
discusses the original license. The terms of this fork do not change
the license of upstream releases or of individual third-party files.
