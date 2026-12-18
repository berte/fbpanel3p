
# Initialization. Create your opts here. Runs before command line processing.
def init():
    # standard autoconf options
    opt_group_new('autoconf', 'Standard autoconf options')
    opt_new("prefix", group = 'autoconf',
        help = "install architecture-independent files", metavar='DIR',
        default = lambda : '/usr')
    opt_new("eprefix", group = 'autoconf',
        help = "install architecture-dependent files", metavar='DIR',
        default = lambda : opt('prefix'))
    opt_new("bindir", group = 'autoconf',
        help = "user executables", metavar='DIR',
        default = lambda : opt('eprefix') + '/bin')
    opt_new("sbindir", group = 'autoconf',
        help = "system executables", metavar='DIR',
        default = lambda : opt('eprefix') + '/sbin')
    opt_new("libexecdir", group = 'autoconf',
        help = "program executables", metavar='DIR',
        default = lambda : opt('eprefix') + '/libexec/' + opt('project_name'))
    opt_new("libdir", group = 'autoconf',
        help = "object code libraries", metavar='DIR',
        default = lambda : opt('eprefix') + '/lib/' + opt('project_name'))
    opt_new("sysconfdir", group = 'autoconf',
        help = "read-only single-machine data", metavar='DIR',
        default = lambda : opt('prefix') + '/etc')
    opt_new("datadir", group = 'autoconf',
        help = "read-only architecture-independent data", metavar='DIR',
        default = lambda : opt('prefix') + '/share/' + opt('project_name'))
    opt_new("localedir", group = 'autoconf',
        help = "languagetranslation files", metavar='DIR',
        default = lambda : opt('datadir') + '/locale')
    opt_new("includedir", group = 'autoconf',
        help = "C header files", metavar='DIR',
        default = lambda : opt('prefix') + '/include')
    opt_new("mandir", group = 'autoconf',
        help = "man documentation", metavar='DIR',
        default = lambda : opt('prefix') + '/man')
    opt_new("infodir", group = 'autoconf',
        help = "info documentation", metavar='DIR',
        default = lambda : opt('prefix') + '/info')
    opt_new("localstatedir", group = 'autoconf',
        help = "modifiable single-machine data in DIR", metavar='DIR',
        default = lambda : opt('prefix') + '/var')
    
    opt_group_new('app', 'Application options', default = True)
    opt_new("project_name", group = 'app',
        help = "Project name", metavar='NAME',
        default = 'fbpanel3')
    opt_new("project_version", group = 'app',
        help = "Project version", metavar='VER',
        default = lambda : detect_project_version())
    opt_new("gtk", group='app', choices=['auto', '3', '4', 'both'], default='auto',
        help="GTK version to build (default: auto, build all available versions)")
    opt_new("x11", group="app",
        help="Enable the X11 backend (required for GTK 3)",
        action=ToggleAction, default=None)
    opt_new("wayland", group="app",
        help="Enable Wayland layer shell for GTK 4 (default: autodetect)",
        action=ToggleAction, default=None)
    opt_new("sound", group = 'app',
        help = "Enable sound plugin (default: autodetect)",
        action = ToggleAction, default = None)

GTK3_VERSION = '--atleast-version=3.22'
GTK4_VERSION = '--atleast-version=4.8'

def resolve_gtk():
    gtk = opt('gtk')
    x11 = opt('x11')
    wayland = opt('wayland')
    if gtk == '3' and wayland:
        raise SystemExit("--wayland requires GTK 4")
    if gtk in ('3', 'both') and x11 is False:
        raise SystemExit("GTK 3 requires X11. Use --gtk=4 for a Wayland-only build.")
    if x11 is False and wayland is False:
        raise SystemExit("Enable at least one of --wayland and --x11.")

    if wayland is None:
        wayland = (gtk != '3' and pkg_exists('gtk4-wayland', GTK4_VERSION) and
            all(pkg_exists(pkg) for pkg in
                ('gtk4-layer-shell-0', 'wayland-client', 'wayland-scanner')))

    have_x11 = x11 is not False and pkg_exists('x11') and pkg_exists('cairo-xlib')
    gtk4_x11 = gtk != '3' and have_x11 and pkg_exists('gtk4-x11', GTK4_VERSION)
    if gtk == 'auto':
        gtk3 = (have_x11 and pkg_exists('gtk+-x11-3.0', GTK3_VERSION) and
            pkg_exists('gmodule-2.0'))
        if x11 and not (gtk3 or gtk4_x11):
            raise SystemExit("--x11 requires GTK with X11, Xlib and cairo-xlib")
        if gtk3:
            gtk = 'both' if gtk4_x11 or wayland else '3'
        elif gtk4_x11 or wayland:
            gtk = '4'
        else:
            raise SystemExit("No usable GTK backend. Install GTK 3 with X11 or GTK 4 "
                "with X11 or Wayland and layer shell.")
        opt_set('gtk', gtk)
    elif gtk != '3' and x11:
        gtk4_x11 = True
    if gtk != '3' and not (gtk4_x11 or wayland):
        raise SystemExit("GTK 4 requires X11 or Wayland and layer shell.")

    opt_set('x11', gtk != '4' or gtk4_x11)
    opt_set('wayland', wayland)
    opt_new('gtk4_x11', default=gtk4_x11)

def resolve():
    resolve_gtk()
    if opt('sound') is None:
        opt_set('sound', pkg_exists('libpulse-mainloop-glib'))
    if opt('sound'):
        opt_new_from_pkg('pulse', 'libpulse-mainloop-glib')

    if opt('wayland'):
        opt_new_from_pkg('layer', 'gtk4-layer-shell-0')
        opt_new_from_pkg('gdk_wl', 'gtk4-wayland')
        opt_new_from_pkg('wl', 'wayland-client')
        opt_new_from_pkg('scanner', 'wayland-scanner', ['wayland_scanner'])

    if opt('gtk') in ('3', 'both'):
        opt_new_from_pkg('gtk3', 'gtk+-x11-3.0', pversion=GTK3_VERSION)
        opt_new_from_pkg('gmodule2', 'gmodule-2.0')
    if opt('gtk') in ('4', 'both'):
        opt_new_from_pkg('gtk4', 'gtk4-x11' if opt('gtk4_x11') else 'gtk4-wayland', pversion=GTK4_VERSION)
    if opt('x11'):
        opt_new_from_pkg('cairo_xlib', 'cairo-xlib')
        opt_new_from_pkg('x11', 'x11')
    opt_new('cflags_extra', default='-I$(TOPDIR)/panel')

def detect_project_name():
    # Hardcode here the name of your project
    # ret = "projectname"

    # Alternatively, take top dir name as a project name
    ret = os.getcwd().split('/')[-1]

    return ret

def detect_project_version():
    ret = open('version', 'r').read().strip()

    return ret

# Give a summary on created configuration
def report():
    str = "Configuration:\n"
    str += "  GTK " + opt("gtk") + "\n"
    if opt('gtk') == 'both' and not opt('gtk4_x11'):
        str += "  X11: GTK 3 only\n"
    else:
        str += "  X11: " + ("yes" if opt("x11") else "no") + "\n"
    str += "  Wayland: " + ("yes" if opt("wayland") else "no") + "\n"
    str += "  Sound plugin:  "
    if opt('sound'):
        str += "yes\n"
    else:
        str += "no\n"
    print(str, end="")

