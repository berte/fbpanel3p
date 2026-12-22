/* SPDX-License-Identifier: GPL-2.0-only */

#include "fbpanel.h"

enum { TRAY_DOCK, TRAY_BEGIN_MESSAGE, TRAY_CANCEL_MESSAGE };
enum { XEMBED_EMBEDDED_NOTIFY, XEMBED_WINDOW_ACTIVATE };
#define XEMBED_MAPPED 1
#define MAX_MESSAGE 65536

typedef struct {
    Window client, socket;
    int x, y, size;
    gboolean mapped;
    GString *message;
    guint remaining;
} TrayIcon;

typedef struct {
    GtkWidget *space;
    Window owner;
    Atom selection, opcode, data, xembed, info;
    GArray *icons;
} Tray;

static void notify(Panel *p, Window target, Atom type, long a, long b, long c, long d)
{
    XEvent e = {0};
    e.xclient.type = ClientMessage;
    e.xclient.window = target;
    e.xclient.message_type = type;
    e.xclient.format = 32;
    e.xclient.data.l[0] = CurrentTime;
    e.xclient.data.l[1] = a;
    e.xclient.data.l[2] = b;
    e.xclient.data.l[3] = c;
    e.xclient.data.l[4] = d;
    XSendEvent(p->display, target, False, target == p->root ? StructureNotifyMask : NoEventMask, &e);
}

static void size_tray(Panel *p)
{
    Tray *t = p->tray;
    int count = 0;
    for (guint i = 0; i < t->icons->len; i++)
        count += g_array_index(t->icons, TrayIcon, i).mapped;
    int lines = p->size / p->icon_size;
    request_length(p, t->space, ((count + lines - 1) / lines) * p->icon_size);
    gtk_widget_set_visible(t->space, count > 0);
}

static void check_mapped(Panel *p, TrayIcon *icon)
{
    Tray *t = p->tray;
    unsigned char *data = NULL;
    unsigned long n, after;
    Atom type;
    int format;
    gboolean mapped = TRUE;
    if (XGetWindowProperty(p->display, icon->client, t->info, 0, 2, False, t->info,
        &type, &format, &n, &after, &data) == Success && format == 32 && n == 2)
        mapped = (((unsigned long *)data)[1] & XEMBED_MAPPED) != 0;
    XFree(data);
    if (mapped != icon->mapped) {
        icon->mapped = mapped;
        if (mapped)
            XMapWindow(p->display, icon->client);
        else
            XUnmapWindow(p->display, icon->socket);
        size_tray(p);
    }
}

static void dock(Panel *p, Window client)
{
    Tray *t = p->tray;
    if (!client || client == t->owner || client == p->xid || client == p->root)
        return;
    for (guint i = 0; i < t->icons->len; i++)
        if (g_array_index(t->icons, TrayIcon, i).client == client)
            return;
    XWindowAttributes attr;
    if (!XGetWindowAttributes(p->display, client, &attr))
        return;
    int size = p->icon_size * p->scale;
    TrayIcon icon = {.client = client, .x = -1, .y = -1};
    /* A client using ParentRelative needs a socket at its own depth. */
    XSetWindowAttributes attributes = {
        .colormap = attr.colormap,
        .background_pixel = WhitePixel(p->display, DefaultScreen(p->display)),
        .border_pixel = 0
    };
    icon.socket = XCreateWindow(p->display, p->xid, 0, 0, size, size, 0,
        attr.depth, InputOutput, attr.visual, CWColormap | CWBackPixel | CWBorderPixel,
        &attributes);
    XSelectInput(p->display, icon.socket, SubstructureRedirectMask | SubstructureNotifyMask);
    XSelectInput(p->display, client, StructureNotifyMask | PropertyChangeMask);
    XAddToSaveSet(p->display, client);
    XReparentWindow(p->display, client, icon.socket, 0, 0);
    XResizeWindow(p->display, client, size, size);
    notify(p, client, t->xembed, XEMBED_EMBEDDED_NOTIFY, 0, icon.socket, 0);
    notify(p, client, t->xembed, XEMBED_WINDOW_ACTIVATE, 0, 0, 0);
    g_array_append_val(t->icons, icon);
    check_mapped(p, &g_array_index(t->icons, TrayIcon, t->icons->len-1));
}

void tray_layout(Panel *p)
{
    Tray *t = p->tray;
    if (!t || !t->icons->len || !gtk_widget_get_mapped(t->space))
        return;
    graphene_rect_t rect;
    if (!gtk_widget_compute_bounds(t->space, p->window, &rect) ||
        rect.size.width < 1 || rect.size.height < 1)
        return;
    int lines = p->size / p->icon_size;
    int size = p->icon_size * p->scale;
    int pos = 0;
    for (guint i = 0; i < t->icons->len; i++) {
        TrayIcon *icon = &g_array_index(t->icons, TrayIcon, i);
        if (!icon->mapped)
            continue;
        int x = rect.origin.x*p->scale + (horizontal(p) ? pos/lines : pos%lines)*size;
        int y = rect.origin.y*p->scale + (horizontal(p) ? pos%lines : pos/lines)*size;
        pos++;
        if (x == icon->x && y == icon->y && size == icon->size)
            continue;
        icon->x = x;
        icon->y = y;
        icon->size = size;
        XMoveResizeWindow(p->display, icon->socket, x, y, size, size);
        XMoveResizeWindow(p->display, icon->client, 0, 0, size, size);
        XMapRaised(p->display, icon->socket);
    }
}

static void remove_icon(Panel *p, guint i, gboolean release)
{
    Tray *t = p->tray;
    TrayIcon *icon = &g_array_index(t->icons, TrayIcon, i);
    if (release) {
        XUnmapWindow(p->display, icon->client);
        XReparentWindow(p->display, icon->client, p->root, 0, 0);
        XRemoveFromSaveSet(p->display, icon->client);
    }
    XDestroyWindow(p->display, icon->socket);
    if (icon->message)
        g_string_free(icon->message, TRUE);
    g_array_remove_index(t->icons, i);
    size_tray(p);
}

void tray_event(Panel *p, XEvent *e)
{
    Tray *t = p->tray;
    if (!t)
        return;
    if (e->type == SelectionClear && e->xselectionclear.selection == t->selection) {
        tray_free(p);
        return;
    }
    if (e->type == ClientMessage && e->xclient.message_type == t->opcode &&
        e->xclient.data.l[1] == TRAY_DOCK) {
        dock(p, e->xclient.data.l[2]);
        return;
    }
    for (guint i = 0; i < t->icons->len; i++) {
        TrayIcon *icon = &g_array_index(t->icons, TrayIcon, i);
        Window w = icon->client;
        if ((e->type == DestroyNotify && e->xdestroywindow.window == w) ||
            (e->type == ReparentNotify && e->xreparent.window == w &&
             e->xreparent.parent != icon->socket)) {
            remove_icon(p, i, FALSE);
            return;
        }
        if (e->type == PropertyNotify && e->xproperty.window == w && e->xproperty.atom == t->info) {
            icon->size = 0;
            check_mapped(p, icon);
        }
        if (e->type == MapRequest && e->xmaprequest.window == w)
            XMapWindow(p->display, w);
        if (e->type == ConfigureRequest && e->xconfigurerequest.window == w)
            icon->size = 0;
        if (e->type != ClientMessage || e->xclient.window != w)
            continue;
        if (e->xclient.message_type == t->opcode) {
            if (icon->message)
                g_string_free(icon->message, TRUE);
            icon->message = NULL;
            if (e->xclient.data.l[1] == TRAY_BEGIN_MESSAGE) {
                icon->remaining = CLAMP(e->xclient.data.l[3], 0, MAX_MESSAGE);
                icon->message = g_string_new(NULL);
            } else if (e->xclient.data.l[1] == TRAY_CANCEL_MESSAGE) {
                gtk_widget_set_tooltip_text(t->space, NULL);
            }
        } else if (e->xclient.message_type == t->data && icon->message) {
            int count = MIN(icon->remaining, sizeof(e->xclient.data.b));
            g_string_append_len(icon->message, e->xclient.data.b, count);
            icon->remaining -= count;
            if (!icon->remaining) {
                g_autofree char *text = g_utf8_make_valid(icon->message->str, -1);
                gtk_widget_set_tooltip_text(t->space, text);
                g_string_free(icon->message, TRUE);
                icon->message = NULL;
            }
        }
    }
}

GtkWidget *tray_new(Panel *p)
{
    if (p->tray)
        return NULL;
    int screen = DefaultScreen(p->display);
    g_autofree char *name = g_strdup_printf("_NET_SYSTEM_TRAY_S%d", screen);
    Atom selection = atom(p, name);
    XGrabServer(p->display);
    if (XGetSelectionOwner(p->display, selection) != None) {
        XUngrabServer(p->display);
        XFlush(p->display);
        return NULL;
    }
    Window owner = XCreateSimpleWindow(p->display, p->root, -1, -1, 1, 1, 0, 0, 0);
    XSetSelectionOwner(p->display, selection, owner, CurrentTime);
    XUngrabServer(p->display);
    if (XGetSelectionOwner(p->display, selection) != owner) {
        XDestroyWindow(p->display, owner);
        return NULL;
    }
    Tray *t = p->tray = g_new0(Tray, 1);
    t->owner = owner;
    t->selection = selection;
    t->opcode = atom(p, "_NET_SYSTEM_TRAY_OPCODE");
    t->data = atom(p, "_NET_SYSTEM_TRAY_MESSAGE_DATA");
    t->xembed = atom(p, "_XEMBED");
    t->info = atom(p, "_XEMBED_INFO");
    t->icons = g_array_new(FALSE, FALSE, sizeof(TrayIcon));
    t->space = gtk_box_new(p->orientation, 0);
    size_tray(p);
    unsigned long orientation = horizontal(p) ? 0 : 1;
    XChangeProperty(p->display, owner, atom(p,"_NET_SYSTEM_TRAY_ORIENTATION"),
        XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&orientation, 1);
    VisualID visual = XVisualIDFromVisual(DefaultVisual(p->display, screen));
    XChangeProperty(p->display, owner, atom(p,"_NET_SYSTEM_TRAY_VISUAL"),
        XA_VISUALID, 32, PropModeReplace, (unsigned char *)&visual, 1);
    notify(p, p->root, atom(p, "MANAGER"), selection, owner, 0, 0);
    return t->space;
}

void tray_free(Panel *p)
{
    Tray *t = p->tray;
    if (!t)
        return;
    while (t->icons->len)
        remove_icon(p, 0, TRUE);
    g_array_unref(t->icons);
    XDestroyWindow(p->display, t->owner);
    XSync(p->display, False);
    g_free(t);
    p->tray = NULL;
}
