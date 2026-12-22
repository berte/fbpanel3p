/* SPDX-License-Identifier: GPL-2.0-only */

#include "fbpanel.h"
#include "strut.h"

#define X11_POLL_MS 60

static Display *connection;
static XErrorHandler previous;

static int xerror(Display *display, XErrorEvent *event)
{
    if (display != connection)
        return previous(display, event);
    if (event->error_code != BadWindow && event->error_code != BadDrawable)
        g_debug("X11 error %u in request %u", event->error_code, event->request_code);
    return 0;
}

static void position(Panel *p, gboolean force)
{
    GdkDisplay *display = gtk_widget_get_display(p->window);
    GListModel *monitors = gdk_display_get_monitors(display);
    guint monitor = MAX(number(p->global, "monitor", 0), 0);
    GdkMonitor *m = g_list_model_get_item(monitors, monitor);
    if (!m)
        m = g_list_model_get_item(monitors, 0);
    if (!m)
        return;
    GdkRectangle g;
    gdk_monitor_get_geometry(m, &g);
    g_object_unref(m);
    gboolean row = horizontal(p);
    int screen = row ? g.width : g.height;
    int length = number(p->global, "width", 100);
    if (p->dynamic) {
        gtk_widget_measure(p->box, p->orientation, -1, NULL, &length, NULL, NULL);
    } else if (!equal(value(p->global, "widthtype", "percent"), "pixel")) {
        length = screen * CLAMP(length, 1, 100) / 100;
    }
    length = CLAMP(length, 1, screen);
    int margin = number(p->global, "xmargin", number(p->global, "margin", 0));
    int inset = MAX(number(p->global, "ymargin", 0), 0);
    const char *align = value(p->global, "allign", value(p->global, "align", "center"));
    int offset = equal(align, "left") ? margin : equal(align, "right") ?
        screen - length - margin : (screen - length) / 2;
    offset = CLAMP(offset, 0, screen - length);
    int w = row ? length : p->size, h = row ? p->size : length;
    int x = g.x + (row ? offset : p->edge == GTK_POS_LEFT ? inset : g.width - w - inset);
    int y = g.y + (!row ? offset : p->edge == GTK_POS_TOP ? inset : g.height - h - inset);
    int scale = gtk_widget_get_scale_factor(p->window);
    if (!force && p->x == x*scale && p->y == y*scale &&
        p->width == w*scale && p->height == h*scale)
        return;
    p->scale = scale;
    p->x = x * scale;
    p->y = y * scale;
    p->width = w * scale;
    p->height = h * scale;
    gtk_window_set_default_size(GTK_WINDOW(p->window), w, h);
    gtk_widget_set_size_request(p->window, w, h);
    XMoveResizeWindow(p->display, p->xid, p->x, p->y, p->width, p->height);
    if (!p->autohide && flag(p->global, "setpartialstrut", TRUE)) {
        unsigned long data[STRUT_FIELDS] = {0};
        int edge = p->edge == GTK_POS_LEFT ? STRUT_LEFT : p->edge == GTK_POS_RIGHT ? STRUT_RIGHT :
            p->edge == GTK_POS_TOP ? STRUT_TOP : STRUT_BOTTOM;
        int s = DefaultScreen(p->display);
        data[edge] = edge == STRUT_LEFT ? p->x + p->width : edge == STRUT_RIGHT ?
            DisplayWidth(p->display, s) - p->x : edge == STRUT_TOP ?
            p->y + p->height : DisplayHeight(p->display, s) - p->y;
        data[STRUT_START(edge)] = row ? p->x : p->y;
        data[STRUT_END(edge)] = data[STRUT_START(edge)] + length * scale - 1;
        XChangeProperty(p->display, p->xid, atom(p, "_NET_WM_STRUT_PARTIAL"),
            XA_CARDINAL, 32, PropModeReplace, (unsigned char *)data, G_N_ELEMENTS(data));
        XChangeProperty(p->display, p->xid, atom(p, "_NET_WM_STRUT"),
            XA_CARDINAL, 32, PropModeReplace, (unsigned char *)data, STRUT_EDGES);
    }
    gtk_widget_queue_draw(p->background);
    XFlush(p->display);
}

static void check_hide(Panel *p)
{
    Window a, b;
    int x, y, dx, dy;
    unsigned mask;
    if (!XQueryPointer(p->display, p->root, &a, &b, &x, &y, &dx, &dy, &mask))
        return;
    gboolean inside = x >= p->x && x < p->x + p->width &&
        y >= p->y && y < p->y + p->height;
    int keep = CLAMP(number(p->global, "heightwhenhidden", PANEL_HIDDEN_HEIGHT), 1, p->size) * p->scale;
    int sx = p->edge == GTK_POS_LEFT ? keep - p->width :
        p->edge == GTK_POS_RIGHT ? p->width - keep : 0;
    int sy = p->edge == GTK_POS_TOP ? keep - p->height :
        p->edge == GTK_POS_BOTTOM ? p->height - keep : 0;
    if (p->hidden)
        inside = inside && x >= p->x + sx && x < p->x + sx + p->width &&
            y >= p->y + sy && y < p->y + sy + p->height;
    gint64 now = g_get_monotonic_time();
    if (inside || p->settings)
        p->last_hover = now;
    gboolean hide = now - p->last_hover > AUTOHIDE_DELAY_SEC * G_TIME_SPAN_SECOND;
    if (hide != p->hidden) {
        p->hidden = hide;
        XMoveWindow(p->display, p->xid, p->x + (hide ? sx : 0), p->y + (hide ? sy : 0));
    }
}

static gboolean tick(gpointer data)
{
    Panel *p = data;
    while (XPending(p->display)) {
        XEvent e;
        XNextEvent(p->display, &e);
        if (e.type == MapNotify && e.xmap.window == p->xid)
            position(p, TRUE);
        if (e.type == ConfigureNotify && e.xconfigure.window == p->root)
            position(p, TRUE);
        tray_event(p, &e);
        desktop_event(p, &e);
    }
    if (p->desktop_dirty || p->clients_dirty)
        desktop_update(p);
    if (p->dynamic)
        position(p, FALSE);
    if (p->autohide)
        check_hide(p);
    tray_layout(p);
    XFlush(p->display);
    return G_SOURCE_CONTINUE;
}

static void start_x11(Panel *p)
{
    connection = p->display = XOpenDisplay(NULL);
    if (!connection)
        g_error("Cannot open the X11 display");
    previous = XSetErrorHandler(xerror);
    GtkWindow *win = GTK_WINDOW(p->window);
    xconf *g = p->global;
    gtk_widget_realize(p->window);
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(win));
    gdk_x11_surface_set_user_time(surface, 0);
    p->xid = gdk_x11_surface_get_xid(surface);
    gdk_display_sync(gtk_widget_get_display(p->window));
    p->root = DefaultRootWindow(p->display);
    XWMHints *hints = XGetWMHints(p->display, p->xid);
    if (hints) {
        hints->flags |= InputHint;
        hints->input = False;
        XSetWMHints(p->display, p->xid, hints);
        XFree(hints);
    }
    XSelectInput(p->display, p->root, PropertyChangeMask | StructureNotifyMask);
    XSelectInput(p->display, p->xid, StructureNotifyMask | SubstructureNotifyMask);
    if (flag(g, "setdocktype", TRUE)) {
        Atom dock = atom(p, "_NET_WM_WINDOW_TYPE_DOCK");
        XChangeProperty(p->display, p->xid, atom(p, "_NET_WM_WINDOW_TYPE"),
            XA_ATOM, 32, PropModeReplace, (unsigned char *)&dock, 1);
    }
    Atom states[] = {atom(p, "_NET_WM_STATE_STICKY"), atom(p, "_NET_WM_STATE_SKIP_TASKBAR"),
        atom(p, "_NET_WM_STATE_SKIP_PAGER"), atom(p, equal(value(g,"layer",""),"below") ?
            "_NET_WM_STATE_BELOW" : "_NET_WM_STATE_ABOVE")};
    XChangeProperty(p->display, p->xid, atom(p, "_NET_WM_STATE"), XA_ATOM, 32,
        PropModeReplace, (unsigned char *)states,
        G_N_ELEMENTS(states) - (flag(g, "setlayer", FALSE) ? 0 : 1));
    unsigned long all = G_MAXUINT32;
    XChangeProperty(p->display, p->xid, atom(p, "_NET_WM_DESKTOP"), XA_CARDINAL, 32,
        PropModeReplace, (unsigned char *)&all, 1);
    p->desktop_widgets = g_ptr_array_new();
    p->desktops = 1;
}

static void ready(Panel *p)
{
    p->clients_dirty = TRUE;
    desktop_update(p);
    position(p, TRUE);
    p->timer = g_timeout_add(X11_POLL_MS, tick, p);
}

static void stop(Panel *p)
{
    g_source_remove(p->timer);
    tray_free(p);
}

static void finish(Panel *p)
{
    desktop_free(p);
    XCloseDisplay(p->display);
    connection = NULL;
    XSetErrorHandler(previous);
}

const PanelBackend x11_backend = {
    .start = start_x11,
    .ready = ready,
    .stop = stop,
    .finish = finish,
    .scroll = desktop_scroll,
    .desktop = desktop_new,
    .tray = tray_new,
    .paint = paint_root
};
