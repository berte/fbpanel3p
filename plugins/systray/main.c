/*
 * Notification callbacks adapted from GNOME Panel's notification area.
 * Copyright (C) 2002 Red Hat, Inc.
 *
 * These portions are free software under the GNU General Public License
 * version 2 or (at your option) any later version, without any warranty.
 * See LICENSE for details.
 */

#include <stdlib.h>
#include <unistd.h>
#include <string.h>

#include <gdk-pixbuf/gdk-pixbuf.h>

#include "panel.h"
#include "misc.h"
#include "plugin.h"
#include "bg.h"
#include "gtkbgbox.h"
#include "gtkbar.h"

#include "eggtraymanager.h"
#include "fixedtip.h"


//#define DEBUGPRN
#include "dbg.h"


typedef struct {
    plugin_instance plugin;
    GtkWidget *box;
    EggTrayManager *tray_manager;
    FbBg *bg;
    gulong sid;
} tray_priv;

static void
tray_bg_changed(FbBg *bg, GtkWidget *widget)
{
    ENTER;
  
    gtk_widget_queue_draw(widget);
    RET();
}

static void
tray_added (EggTrayManager *manager, GtkWidget *icon, tray_priv *tr)
{
    ENTER;
    gtk_container_add(GTK_CONTAINER(tr->box), icon);
    gtk_widget_show(icon);
    gdk_display_sync(gtk_widget_get_display(icon));
    tray_bg_changed(NULL, tr->plugin.pwid);
    RET();
}

static void
tray_removed (EggTrayManager *manager, GtkWidget *icon, tray_priv *tr)
{
    ENTER;
    DBG("del icon\n");
    tray_bg_changed(NULL, tr->plugin.pwid);
    RET();
}

static void
message_sent (EggTrayManager *manager, GtkWidget *icon, const char *text,
    glong id, glong timeout, void *data)
{
    tray_priv *tr = data;
    panel *p = tr->plugin.panel;
    int x, y;
    gdk_window_get_origin(gtk_widget_get_window(icon), &x, &y);
    gboolean vertical = p->orientation == GTK_ORIENTATION_VERTICAL;
    int edge = vertical ? p->ax : p->ay;
    if (p->edge == EDGE_LEFT)
        edge += p->aw;
    if (p->edge == EDGE_TOP)
        edge += p->ah;
    fixed_tip_show(0, x, y, vertical, edge, text);
    RET();
}

static void
message_cancelled (EggTrayManager *manager, GtkWidget *icon, glong id,
    void *data)
{
    ENTER;
    RET();
}

static void
tray_destructor(plugin_instance *p)
{
    tray_priv *tr = (tray_priv *) p;

    ENTER;
    g_signal_handler_disconnect(tr->bg, tr->sid);
    g_object_unref(tr->bg);
    /* Make sure we drop the manager selection */
    if (tr->tray_manager)
        g_object_unref(G_OBJECT(tr->tray_manager));
    fixed_tip_hide();
    RET();
}


static int
tray_constructor(plugin_instance *p)
{
    tray_priv *tr;
    GdkScreen *screen;
    ENTER;
    tr = (tray_priv *) p;
    class_get("tray");
    tr->box = gtk_bar_new(p->panel->orientation, 0,
        p->panel->max_elem_height, p->panel->max_elem_height);
    gtk_bar_set_dimension(GTK_BAR(tr->box), p->panel->height / p->panel->max_elem_height);
    gtk_container_add(GTK_CONTAINER(p->pwid), tr->box);
    gtk_widget_show(tr->box);
    tr->bg = fb_bg_get_for_display();
    tr->sid = g_signal_connect(tr->bg, "changed",
        G_CALLBACK(tray_bg_changed), p->pwid);
    
    screen = gtk_widget_get_screen(p->panel->topgwin);
    
    if (egg_tray_manager_check_running(screen)) {
        tr->tray_manager = NULL;
        DBG("tray: another systray already running\n");
        RET(1);
    }
    tr->tray_manager = egg_tray_manager_new ();
    if (!egg_tray_manager_manage_screen (tr->tray_manager, screen))
        g_printerr("tray: can't get the system tray manager selection\n");
    
    g_signal_connect(tr->tray_manager, "tray_icon_added",
        G_CALLBACK(tray_added), tr);
    g_signal_connect(tr->tray_manager, "tray_icon_removed",
        G_CALLBACK(tray_removed), tr);
    g_signal_connect(tr->tray_manager, "message_sent",
        G_CALLBACK(message_sent), tr);
    g_signal_connect(tr->tray_manager, "message_cancelled",
        G_CALLBACK(message_cancelled), tr);
    
    gtk_widget_show_all(tr->box);
    RET(1);

}


static plugin_class class = {
    .count       = 0,
    .type        = "tray",
    .name        = "System tray",
    .version     = "1.0",
    .description = "System tray aka Notification Area",
    .priv_size   = sizeof(tray_priv),

    .constructor = tray_constructor,
    .destructor = tray_destructor,
};
static plugin_class *class_ptr = (plugin_class *) &class;
