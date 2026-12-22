/* SPDX-License-Identifier: GPL-2.0-only */

#include "fbpanel.h"
#include "neticon.h"
#include <cairo-xlib.h>

/* XGetWindowProperty measures the request in 32-bit units. */
#define MAX_PROPERTY_WORDS (1L << 24)
#define ICON_ONLY_WIDTH_PX 40
#define MINIMIZED_OPACITY 0.65
#define MAX_DESKTOPS 64
#define CURRENT_DESK_ALPHA 0.55
#define OTHER_DESK_ALPHA 0.18
#define TASK_ICON_PADDING_PX 2

typedef struct {
    Panel *panel;
    GtkWidget *widget;
    xconf *config;
    const char *type;
    gboolean shaded;
    GHashTable *customized;
} Desktop;

typedef struct {
    Window id;
    guint desk;
    gboolean skip_task, skip_pager, hidden, urgent, shaded;
    int x, y, w, h;
} Client;

typedef struct {
    Desktop *desktop;
    Window window;
    guint desk;
} Target;

static unsigned char *property(Panel *p, Window w, const char *name, Atom type,
    int format, unsigned long *count)
{
    unsigned char *data = NULL;
    unsigned long length, after;
    Atom actual;
    int bits;
    if (count)
        *count = 0;
    if (XGetWindowProperty(p->display, w, atom(p, name), 0, MAX_PROPERTY_WORDS, False,
        type, &actual, &bits, &length, &after, &data) != Success ||
        !length || bits != format || actual != type) {
        XFree(data);
        return NULL;
    }
    if (count)
        *count = length;
    return data;
}

static unsigned long first(Panel *p, Window w, const char *name, Atom type, unsigned long def)
{
    unsigned long *data = (unsigned long *)property(p, w, name, type, 32, NULL);
    unsigned long result = data ? *data : def;
    XFree(data);
    return result;
}

static void send(Panel *p, Window w, const char *name, long a, long b, long c)
{
    XEvent event = {0};
    event.xclient.type = ClientMessage;
    event.xclient.window = w;
    event.xclient.message_type = atom(p, name);
    event.xclient.format = 32;
    event.xclient.data.l[0] = a;
    event.xclient.data.l[1] = b;
    event.xclient.data.l[2] = c;
    XSendEvent(p->display, p->root, False, SubstructureRedirectMask | SubstructureNotifyMask, &event);
    XFlush(p->display);
}

void paint_root(Panel *p, cairo_t *cr, int x, int y)
{
    Pixmap pix = first(p, p->root, "_XROOTPMAP_ID", XA_PIXMAP, None);
    Window root;
    int dx, dy;
    unsigned int w, h, border, depth;
    int s = DefaultScreen(p->display);
    if (!pix || !XGetGeometry(p->display, pix, &root, &dx, &dy, &w, &h, &border, &depth)
        || depth != DefaultDepth(p->display, s))
        return;
    cairo_surface_t *surface = cairo_xlib_surface_create(p->display, pix,
        DefaultVisual(p->display, s), w, h);
    cairo_save(cr);
    cairo_set_source_surface(cr, surface, -x, -y);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_REPEAT);
    cairo_paint(cr);
    cairo_restore(cr);
    cairo_surface_destroy(surface);
}

static char *title(Panel *p, Window w)
{
    unsigned char *data = property(p, w, "_NET_WM_NAME", atom(p, "UTF8_STRING"), 8, NULL);
    if (!data)
        XFetchName(p->display, w, (char **)&data);
    char *result = g_utf8_make_valid(data ? (char *)data : "Window", -1);
    XFree(data);
    return result;
}

static GArray *clients(Panel *p, gboolean stacking)
{
    unsigned long n;
    unsigned long *ids = (unsigned long *)property(p, p->root,
        stacking ? "_NET_CLIENT_LIST_STACKING" : "_NET_CLIENT_LIST", XA_WINDOW, 32, &n);
    GArray *result = g_array_new(FALSE, FALSE, sizeof(Client));
    for (unsigned long i = 0; i < n; i++) {
        Window w = ids[i];
        if (w == p->xid)
            continue;
        Atom type = first(p, w, "_NET_WM_WINDOW_TYPE", XA_ATOM, None);
        if (type == atom(p, "_NET_WM_WINDOW_TYPE_DESKTOP") ||
            type == atom(p, "_NET_WM_WINDOW_TYPE_DOCK") ||
            type == atom(p, "_NET_WM_WINDOW_TYPE_SPLASH"))
            continue;
        XWindowAttributes attr;
        if (!XGetWindowAttributes(p->display, w, &attr) || attr.override_redirect)
            continue;
        XSelectInput(p->display, w, StructureNotifyMask | PropertyChangeMask);
        Client client = {.id = w, .w = attr.width, .h = attr.height};
        Window child;
        XTranslateCoordinates(p->display, w, p->root, 0, 0, &client.x, &client.y, &child);
        client.desk = first(p, w, "_NET_WM_DESKTOP", XA_CARDINAL, p->current);
        unsigned long len;
        Atom *states = (Atom *)property(p, w, "_NET_WM_STATE", XA_ATOM, 32, &len);
        for (unsigned long j = 0; j < len; j++) {
            Atom state = states[j];
            client.skip_task |= state == atom(p, "_NET_WM_STATE_SKIP_TASKBAR");
            client.skip_pager |= state == atom(p, "_NET_WM_STATE_SKIP_PAGER");
            client.hidden |= state == atom(p, "_NET_WM_STATE_HIDDEN");
            client.shaded |= state == atom(p, "_NET_WM_STATE_SHADED");
            client.urgent |= state == atom(p, "_NET_WM_STATE_DEMANDS_ATTENTION");
        }
        XFree(states);
        XWMHints *hints = XGetWMHints(p->display, w);
        if (hints) {
            client.urgent |= (hints->flags & XUrgencyHint) != 0;
            XFree(hints);
        }
        g_array_append_val(result, client);
    }
    XFree(ids);
    return result;
}

static void switch_desk(Panel *p, guint desk)
{
    if (desk < p->desktops)
        send(p, p->root, "_NET_CURRENT_DESKTOP", desk, CurrentTime, 0);
}

void desktop_scroll(Panel *p, int delta)
{
    switch_desk(p, (p->current + p->desktops + delta) % p->desktops);
}

static void activate(Target *target)
{
    Panel *p = target->desktop->panel;
    if (target->desk != p->current)
        switch_desk(p, target->desk);
    send(p, target->window, "_NET_ACTIVE_WINDOW", 2, CurrentTime, p->active);
}

static void minimize(Target *target)
{
    Panel *p = target->desktop->panel;
    XIconifyWindow(p->display, target->window, DefaultScreen(p->display));
}

static void task_action(GtkButton *button, Target *target)
{
    Panel *p = target->desktop->panel;
    const char *action = gtk_widget_get_name(GTK_WIDGET(button));
    if (equal(action, "close"))
        send(p, target->window, "_NET_CLOSE_WINDOW", CurrentTime, 2, 0);
    else if (equal(action, "minimize"))
        minimize(target);
    else if (equal(action, "maximize"))
        send(p, target->window, "_NET_WM_STATE", 2,
            atom(p, "_NET_WM_STATE_MAXIMIZED_VERT"), atom(p, "_NET_WM_STATE_MAXIMIZED_HORZ"));
    else if (equal(action, "move"))
        send(p, target->window, "_NET_WM_DESKTOP",
            GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(button), "desk")), 2, 0);
    else
        activate(target);
    GtkWidget *popup = gtk_widget_get_ancestor(GTK_WIDGET(button), GTK_TYPE_POPOVER);
    gtk_popover_popdown(GTK_POPOVER(popup));
}

static void task_popup(GtkMenuButton *button, gpointer data)
{
    Target *target = data;
    Panel *p = target->desktop->panel;
    GtkWidget *popup = gtk_popover_new();
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, TASK_MENU_GAP_PX);
    gtk_popover_set_child(GTK_POPOVER(popup), box);
    const char *actions[] = {"activate", "minimize", "maximize", "close"};
    const char *labels[] = {"Activate", "Minimize", "Toggle maximize", "Close"};
    for (guint i = 0; i < G_N_ELEMENTS(actions); i++) {
        GtkWidget *item = gtk_button_new_with_label(labels[i]);
        gtk_widget_set_name(item, actions[i]);
        g_signal_connect(item, "clicked", G_CALLBACK(task_action), target);
        gtk_box_append(GTK_BOX(box), item);
    }
    for (guint i = 0; i < p->desktops; i++) {
        if (i == target->desk)
            continue;
        g_autofree char *label = g_strdup_printf("Move to workspace %u", i+1);
        GtkWidget *item = gtk_button_new_with_label(label);
        gtk_widget_set_name(item, "move");
        g_object_set_data(G_OBJECT(item), "desk", GUINT_TO_POINTER(i));
        g_signal_connect(item, "clicked", G_CALLBACK(task_action), target);
        gtk_box_append(GTK_BOX(box), item);
    }
    gtk_menu_button_set_popover(button, popup);
    gtk_popover_set_position(GTK_POPOVER(popup), p->popup_side);
}

static void task_press(GtkGestureClick *gesture, int count, double x, double y, Target *target)
{
    Panel *p = target->desktop->panel;
    guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
    gtk_gesture_set_state(GTK_GESTURE(gesture), GTK_EVENT_SEQUENCE_CLAIMED);
    if (button == GDK_BUTTON_SECONDARY) {
        GtkWidget *w = gtk_event_controller_get_widget(GTK_EVENT_CONTROLLER(gesture));
        gtk_menu_button_popup(GTK_MENU_BUTTON(w));
    } else if (button == GDK_BUTTON_MIDDLE)
        XLowerWindow(p->display, target->window);
    else if (button == GDK_BUTTON_PRIMARY && target->window == p->active)
        minimize(target);
    else if (button == GDK_BUTTON_PRIMARY)
        activate(target);
}

static gboolean task_scroll(GtkEventControllerScroll *ctl, double dx, double dy, Target *target)
{
    if (dy < 0)
        activate(target);
    else
        minimize(target);
    return TRUE;
}

static GtkWidget *task_icon(Panel *p, Window w)
{
    unsigned long n;
    unsigned long *data = (unsigned long *)property(p, w, "_NET_WM_ICON", XA_CARDINAL, 32, &n);
    int size = MAX(1, p->icon_size - TASK_ICON_PADDING_PX);
    g_autoptr(GdkPixbuf) pix = net_icon(data, n, size, size);
    XFree(data);
    if (!pix)
        return panel_image(NULL, "application-x-executable", size);
    GdkTexture *texture = gdk_texture_new_for_pixbuf(pix);
    GtkWidget *image = gtk_image_new_from_paintable(GDK_PAINTABLE(texture));
    g_object_unref(texture);
    gtk_image_set_pixel_size(GTK_IMAGE(image), size);
    return image;
}

static GtkWidget *task_button(Desktop *d, Client *client)
{
    Panel *p = d->panel;
    GtkWidget *button = gtk_menu_button_new();
    gtk_menu_button_set_has_frame(GTK_MENU_BUTTON(button), FALSE);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, TASK_ICON_GAP_PX);
    gtk_box_append(GTK_BOX(row), task_icon(p, client->id));
    g_autofree char *name = title(p, client->id);
    if (!flag(d->config, "iconsonly", FALSE) && (horizontal(p) || p->size > ICON_ONLY_WIDTH_PX)) {
        GtkWidget *label = gtk_label_new(name);
        gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(label), task_label_chars(d->config));
        gtk_box_append(GTK_BOX(row), label);
    }
    if (flag(d->config, "tooltips", TRUE))
        gtk_widget_set_tooltip_text(button, name);
    gtk_menu_button_set_child(GTK_MENU_BUTTON(button), row);
    Target *target = g_new0(Target, 1);
    target->desktop = d;
    target->window = client->id;
    target->desk = client->desk;
    g_object_set_data_full(G_OBJECT(button), "target", target, g_free);
    gtk_menu_button_set_create_popup_func(GTK_MENU_BUTTON(button), task_popup, target, NULL);
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
    g_signal_connect(click, "pressed", G_CALLBACK(task_press), target);
    gtk_widget_add_controller(button, GTK_EVENT_CONTROLLER(click));
    if (flag(d->config, "usemousewheel", TRUE)) {
        GtkEventController *wheel = gtk_event_controller_scroll_new(
            GTK_EVENT_CONTROLLER_SCROLL_VERTICAL | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
        g_signal_connect(wheel, "scroll", G_CALLBACK(task_scroll), target);
        gtk_widget_add_controller(button, wheel);
    }
    if (client->id == p->active)
        gtk_widget_add_css_class(button, "active");
    if (client->urgent && flag(d->config, "useurgencyhint", TRUE))
        gtk_widget_add_css_class(button, "urgent");
    if (client->hidden)
        gtk_widget_set_opacity(button, MINIMIZED_OPACITY);
    return button;
}

static void taskbar(Desktop *d, GArray *list)
{
    GtkWidget *child;
    while ((child = gtk_widget_get_first_child(d->widget)))
        gtk_box_remove(GTK_BOX(d->widget), child);
    for (guint i = 0; i < list->len; i++) {
        Client *c = &g_array_index(list, Client, i);
        if (c->skip_task || (c->skip_pager && !flag(d->config, "acceptskippager", TRUE)) ||
            (c->desk != d->panel->current && c->desk != G_MAXUINT && !flag(d->config, "showalldesks", FALSE)) ||
            !flag(d->config, c->hidden ? "showiconified" : "showmapped", TRUE))
            continue;
        gtk_box_append(GTK_BOX(d->widget), task_button(d, c));
    }
}

static void draw_pager(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    Desktop *d = data;
    Panel *p = d->panel;
    int s = DefaultScreen(p->display);
    double w = horizontal(p) ? (double)width/p->desktops : width;
    double h = horizontal(p) ? height : (double)height/p->desktops;
    double sx = w / DisplayWidth(p->display, s), sy = h / DisplayHeight(p->display, s);
    GArray *list = g_object_get_data(G_OBJECT(area), "windows");
    for (guint i = 0; i < p->desktops; i++) {
        cairo_save(cr);
        cairo_translate(cr, horizontal(p) ? i*w : 0, horizontal(p) ? 0 : i*h);
        cairo_rectangle(cr, 0, 0, w-1, h-1);
        cairo_clip(cr);
        if (flag(d->config, "showwallpaper", TRUE)) {
            cairo_save(cr);
            cairo_scale(cr, sx, sy);
            paint_root(p, cr, 0, 0);
            cairo_restore(cr);
        }
        cairo_set_source_rgba(cr, .21, .38, .56, p->current == i ? CURRENT_DESK_ALPHA : OTHER_DESK_ALPHA);
        cairo_paint(cr);
        for (guint j = 0; list && j < list->len; j++) {
            Client *c = &g_array_index(list, Client, j);
            if (c->skip_pager || c->hidden || (c->desk != i && c->desk != G_MAXUINT))
                continue;
            cairo_set_source_rgba(cr, .1, .14, .2,
                c->id == p->active ? PAGER_ACTIVE_WINDOW_ALPHA : PAGER_INACTIVE_WINDOW_ALPHA);
            cairo_rectangle(cr, c->x*sx, c->y*sy, c->w*sx, c->shaded ? PAGER_SHADED_HEIGHT_PX : c->h*sy);
            cairo_fill(cr);
        }
        cairo_restore(cr);
    }
}

static void desk_click(GtkGestureClick *gesture, int count, double x, double y, Desktop *d)
{
    Panel *p = d->panel;
    if (equal(d->type, "pager")) {
        double pos = horizontal(p) ? x / gtk_widget_get_width(d->widget) :
            y / gtk_widget_get_height(d->widget);
        switch_desk(p, pos * p->desktops);
    } else if (equal(d->type, "wincmd")) {
        guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
        const char *what = button == GDK_BUTTON_PRIMARY ? value(d->config, "button1", "iconify") :
            button == GDK_BUTTON_MIDDLE ? value(d->config, "button2", "shade") : "none";
        if (equal(what, "iconify")) {
            send(p, p->root, "_NET_SHOWING_DESKTOP",
                !first(p, p->root, "_NET_SHOWING_DESKTOP", XA_CARDINAL, 0), 0, 0);
        } else if (equal(what, "shade")) {
            d->shaded = !d->shaded;
            g_autoptr(GArray) list = clients(p, FALSE);
            for (guint i = 0; i < list->len; i++) {
                Client *c = &g_array_index(list, Client, i);
                if (c->desk == p->current || c->desk == G_MAXUINT)
                    send(p, c->id, "_NET_WM_STATE", d->shaded, atom(p,"_NET_WM_STATE_SHADED"), 0);
            }
        }
    } else {
        desktop_scroll(p, 1);
    }
}

static void customize_icon(Desktop *d, Window w)
{
    Panel *p = d->panel;
    if (g_hash_table_contains(d->customized, GSIZE_TO_POINTER(w)))
        return;
    XClassHint hint = {0};
    if (!XGetClassHint(p->display, w, &hint))
        return;
    xconf *rule = NULL;
    for (int i = 0; (rule = xconf_find(d->config, "application", i)); i++) {
        const char *name = value(rule, "appname", NULL);
        const char *cls = value(rule, "classname", NULL);
        if ((!name || equal(name, hint.res_name)) && (!cls || equal(cls, hint.res_class)))
            break;
    }
    XFree(hint.res_name);
    XFree(hint.res_class);
    const char *path = value(rule, "image", NULL);
    const char *icon = value(rule, "icon", NULL);
    if (!rule) {
        if (first(p, w, "_NET_WM_ICON", XA_CARDINAL, 0))
            return;
        XWMHints *hints = XGetWMHints(p->display, w);
        gboolean has_icon = hints && (hints->flags & IconPixmapHint);
        XFree(hints);
        if (has_icon)
            return;
        path = value(d->config, "defaulticon", NULL);
    }
    g_autofree char *found = NULL;
    if (icon) {
        GtkIconTheme *theme = gtk_icon_theme_get_for_display(gdk_display_get_default());
        if (gtk_icon_theme_has_icon(theme, icon)) {
            g_autoptr(GtkIconPaintable) paintable = gtk_icon_theme_lookup_icon(theme, icon,
                NULL, WINDOW_ICON_SIZE, 1, GTK_TEXT_DIR_NONE, 0);
            g_autoptr(GFile) file = gtk_icon_paintable_get_file(paintable);
            if (file)
                path = found = g_file_get_path(file);
        }
    }
    if (!path)
        return;
    g_autoptr(GdkPixbuf) pix = gdk_pixbuf_new_from_file_at_scale(path,
        WINDOW_ICON_SIZE, WINDOW_ICON_SIZE, TRUE, NULL);
    if (!pix)
        return;
    int width = gdk_pixbuf_get_width(pix), height = gdk_pixbuf_get_height(pix);
    int channels = gdk_pixbuf_get_n_channels(pix);
    g_autofree gulong *argb = g_new(gulong, 2 + width*height);
    argb[0] = width;
    argb[1] = height;
    for (int y = 0; y < height; y++) {
        guchar *pixel = gdk_pixbuf_get_pixels(pix) + gdk_pixbuf_get_rowstride(pix)*y;
        for (int x = 0; x < width; x++, pixel += channels)
            argb[2+y*width+x] = ((gulong)(channels == 4 ? pixel[3] : 255) << 24) |
                (pixel[0]<<16) | (pixel[1]<<8) | pixel[2];
    }
    g_hash_table_add(d->customized, GSIZE_TO_POINTER(w));
    XChangeProperty(p->display, w, atom(p,"_NET_WM_ICON"), XA_CARDINAL, 32,
        PropModeReplace, (unsigned char *)argb, width*height+2);
}

GtkWidget *desktop_new(Panel *p, const char *type, xconf *config)
{
    Desktop *d = g_new0(Desktop, 1);
    d->panel = p;
    d->type = type;
    d->config = config;
    g_ptr_array_add(p->desktop_widgets, d);
    if (equal(type, "icons")) {
        d->customized = g_hash_table_new(g_direct_hash, g_direct_equal);
        return NULL;
    }
    if (equal(type, "taskbar")) {
        d->widget = gtk_box_new(p->orientation, TASK_GAP_PX);
        gtk_widget_set_overflow(d->widget, GTK_OVERFLOW_HIDDEN);
        return d->widget;
    }
    if (equal(type, "pager")) {
        d->widget = gtk_drawing_area_new();
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(d->widget), draw_pager, d, NULL);
    } else {
        d->widget = gtk_button_new();
        gtk_button_set_has_frame(GTK_BUTTON(d->widget), FALSE);
        if (equal(type, "wincmd"))
            gtk_button_set_child(GTK_BUTTON(d->widget), panel_image(config, "user-desktop", p->icon_size));
    }
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);
    g_signal_connect(click, "pressed", G_CALLBACK(desk_click), d);
    gtk_widget_add_controller(d->widget, GTK_EVENT_CONTROLLER(click));
    return d->widget;
}

void desktop_update(Panel *p)
{
    p->desktops = CLAMP(first(p,p->root,"_NET_NUMBER_OF_DESKTOPS",XA_CARDINAL,1), 1, MAX_DESKTOPS);
    p->current = MIN(first(p,p->root,"_NET_CURRENT_DESKTOP",XA_CARDINAL,0), p->desktops-1);
    p->active = first(p,p->root,"_NET_ACTIVE_WINDOW",XA_WINDOW,None);
    g_autoptr(GArray) list = p->clients_dirty ? clients(p, FALSE) : NULL;
    for (guint i = 0; i < p->desktop_widgets->len; i++) {
        Desktop *d = g_ptr_array_index(p->desktop_widgets, i);
        if (equal(d->type, "pager")) {
            int s = DefaultScreen(p->display);
            double ratio = (double)DisplayWidth(p->display, s) / DisplayHeight(p->display, s);
            request_length(p, d->widget, p->desktops * (int)(p->size * (horizontal(p) ? ratio : 1./ratio)));
            GArray *windows = clients(p, TRUE);
            g_object_set_data_full(G_OBJECT(d->widget), "windows", windows, (GDestroyNotify)g_array_unref);
            gtk_widget_queue_draw(d->widget);
        } else if (equal(d->type, "taskbar") && list) {
            taskbar(d, list);
        } else if (equal(d->type, "icons") && list) {
            for (guint j = 0; j < list->len; j++)
                customize_icon(d, g_array_index(list, Client, j).id);
        } else if (equal(d->type,"deskno") || equal(d->type,"deskno2")) {
            g_autofree char *num = g_strdup_printf("%u", p->current + 1);
            const char *name = num;
            unsigned long n;
            char *names = (char *)property(p, p->root, "_NET_DESKTOP_NAMES", atom(p, "UTF8_STRING"), 8, &n);
            if (names && equal(d->type, "deskno2")) {
                gsize pos = 0;
                for (guint j = 0; j < p->current && pos < n; j++)
                    pos += strlen(names + pos) + 1;
                if (pos < n && g_utf8_validate(names + pos, -1, NULL))
                    name = names + pos;
            }
            gtk_button_set_label(GTK_BUTTON(d->widget), name);
            XFree(names);
        }
    }
    p->desktop_dirty = p->clients_dirty = FALSE;
}

void desktop_event(Panel *p, XEvent *e)
{
    if (e->type == PropertyNotify) {
        Atom prop = e->xproperty.atom;
        if (prop == atom(p, "_XROOTPMAP_ID")) {
            gtk_widget_queue_draw(p->background);
            p->desktop_dirty = TRUE;
        } else if (prop == atom(p, "_NET_CLIENT_LIST_STACKING")) {
            p->desktop_dirty = TRUE;
        } else if (prop == atom(p,"_NET_CLIENT_LIST") || prop == atom(p,"_NET_ACTIVE_WINDOW") ||
            prop == atom(p,"_NET_NUMBER_OF_DESKTOPS") || prop == atom(p,"_NET_CURRENT_DESKTOP") ||
            prop == atom(p,"_NET_DESKTOP_NAMES") || prop == atom(p,"_NET_WM_DESKTOP") ||
            prop == atom(p,"_NET_WM_NAME") || prop == XA_WM_NAME ||
            prop == atom(p,"_NET_WM_ICON") || prop == atom(p,"_NET_WM_STATE") || prop == XA_WM_HINTS)
            p->clients_dirty = TRUE;
    } else if (e->type == ConfigureNotify && e->xconfigure.window != p->xid) {
        p->desktop_dirty = TRUE;
    } else if (e->type == DestroyNotify) {
        for (guint i = 0; i < p->desktop_widgets->len; i++) {
            Desktop *d = g_ptr_array_index(p->desktop_widgets, i);
            if (d->customized)
                g_hash_table_remove(d->customized, GSIZE_TO_POINTER(e->xdestroywindow.window));
        }
        p->clients_dirty = TRUE;
    }
}

void desktop_free(Panel *p)
{
    for (guint i = 0; i < p->desktop_widgets->len; i++) {
        Desktop *d = g_ptr_array_index(p->desktop_widgets, i);
        g_clear_pointer(&d->customized, g_hash_table_destroy);
        g_free(d);
    }
    g_ptr_array_free(p->desktop_widgets, TRUE);
}
