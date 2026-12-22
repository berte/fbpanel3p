/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL4_H
#define FBPANEL4_H

#include <gtk/gtk.h>
#include "config.h"
#include "defaults.h"

#define TASK_GAP_PX 2
#define TASK_MENU_GAP_PX 2
#define TASK_ICON_GAP_PX 3
#define TASK_DEFAULT_WIDTH_PX 150
#define TASK_AVERAGE_CHAR_PX 8
#define AUTOHIDE_DELAY_SEC 1
#ifdef GTK4_X11
#include <gdk/x11/gdkx.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#endif
#include "xconf.h"

typedef struct Panel Panel;

typedef struct {
    void (*start)(Panel *);
    void (*ready)(Panel *);
    void (*stop)(Panel *);
    void (*finish)(Panel *);
    void (*scroll)(Panel *, int);
    GtkWidget *(*desktop)(Panel *, const char *, xconf *);
    GtkWidget *(*tray)(Panel *);
    void (*paint)(Panel *, cairo_t *, int, int);
} PanelBackend;

struct Panel {
    const PanelBackend *backend;
    GtkWidget *window, *box, *background, *settings;
    GtkOrientation orientation;
    GtkPositionType edge, popup_side;
    xconf *profile, *global;
    int size, icon_size, scale, radius;
    int x, y, width, height;
    gboolean dynamic, autohide, hidden;
    gint64 last_hover;
    GMainLoop *loop;
#ifdef GTK4_X11
    guint timer;
    Display *display;
    Window root, xid;
    GPtrArray *desktop_widgets;
    guint current, desktops;
    Window active;
    gboolean desktop_dirty, clients_dirty;
#endif
    gpointer tray;
    struct Wayland *wayland;
};

static inline const char *value(xconf *c, const char *key, const char *fallback)
{
    xconf *item = xconf_find(c, (char *)key, 0);
    return item && item->value ? item->value : fallback;
}

static inline int number(xconf *c, const char *key, int fallback)
{
    int result = fallback;
    xconf_get_int(xconf_find(c, (char *)key, 0), &result);
    return result;
}

/* Profiles give a pixel limit. GTK labels take an approximate character count. */
static inline int task_label_chars(xconf *config)
{
    int width = number(config, "maxtaskwidth", TASK_DEFAULT_WIDTH_PX);
    return MAX(1, width / TASK_AVERAGE_CHAR_PX);
}

static inline gboolean equal(const char *a, const char *b)
{
    return a && b && !g_ascii_strcasecmp(a, b);
}

static inline gboolean flag(xconf *c, const char *key, gboolean fallback)
{
    const char *s = value(c, key, NULL);
    return s ? equal(s, "true") || equal(s, "yes") || equal(s, "1") : fallback;
}

static inline gboolean horizontal(Panel *p)
{
    return p->orientation == GTK_ORIENTATION_HORIZONTAL;
}

static inline void request_length(Panel *p, GtkWidget *w, int length)
{
    gtk_widget_set_size_request(w, horizontal(p) ? length : -1, horizontal(p) ? -1 : length);
}

#ifdef GTK4_X11
static inline Atom atom(Panel *p, const char *name)
{
    return XInternAtom(p->display, name, False);
}
#endif

gchar *panel_get_profile_file(void);
void reload_panel(Panel *p);
void show_settings(Panel *p);
void launch(const char *command);
GtkWidget *panel_image(xconf *config, const char *fallback, int size);
GtkWidget *make_widget(Panel *p, const char *type, xconf *config);
GtkWidget *monitor_new(Panel *p, const char *type, xconf *config);
#ifdef GTK4_X11
extern const PanelBackend x11_backend;
GtkWidget *desktop_new(Panel *p, const char *type, xconf *config);
void desktop_update(Panel *p);
void desktop_event(Panel *p, XEvent *event);
void desktop_free(Panel *p);
void desktop_scroll(Panel *p, int delta);
void paint_root(Panel *p, cairo_t *cr, int x, int y);
GtkWidget *tray_new(Panel *p);
void tray_layout(Panel *p);
void tray_event(Panel *p, XEvent *event);
void tray_free(Panel *p);
#endif
#ifdef WAYLAND
extern const PanelBackend wayland_backend;
GtkWidget *notifier_new(Panel *p);
#endif
#endif
