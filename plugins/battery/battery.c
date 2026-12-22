#include "misc.h"
#include "plugin.h"
#include "panel.h"
#include "icon.h"
#include <sys/ioctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>

#define BATTERY_UPDATE_MS 2000

//#define DEBUGPRN
#include "dbg.h"

typedef struct {
    plugin_instance plugin;
    GtkWidget *image;
    int timer;
    gfloat level;
    gboolean charging;
    gboolean exist;
} battery_priv;

static gboolean battery_update_os(battery_priv *c);

#if defined __linux__
#include "os_linux.c"
#else

static gboolean
battery_update_os(battery_priv *c)
{
    c->exist = FALSE;
    return FALSE;
}

#endif

static gboolean
battery_update(battery_priv *c)
{
    ENTER;
    battery_update_os(c);
    if (c->exist) {
        g_autofree char *buf = g_strdup_printf("<b>Battery:</b> %d%%%s",
            (int) c->level, c->charging ? "\nCharging" : "");
        gtk_widget_set_tooltip_markup(c->plugin.pwid, buf);
    } else {
        gtk_widget_set_tooltip_markup(c->plugin.pwid,
            "Running on AC\nNo battery found");
    }
    g_autoptr(GIcon) icon = battery_icon(CLAMP(c->level, 0, BATTERY_FULL_PERCENT),
        c->charging, c->exist);
    gtk_image_set_from_gicon(GTK_IMAGE(c->image), icon, GTK_ICON_SIZE_BUTTON);
    RET(TRUE);
}


static int
battery_constructor(plugin_instance *p)
{
    battery_priv *c;

    ENTER;
    c = (battery_priv *) p;
    c->image = gtk_image_new();
    gtk_image_set_pixel_size(GTK_IMAGE(c->image), p->panel->max_elem_height);
    gtk_container_add(GTK_CONTAINER(p->pwid), c->image);
    gtk_widget_show(c->image);
    c->timer = g_timeout_add(BATTERY_UPDATE_MS, (GSourceFunc) battery_update, c);
    battery_update(c);
    RET(1);
}

static void
battery_destructor(plugin_instance *p)
{
    battery_priv *c = (battery_priv *) p;

    ENTER;
    if (c->timer)
        g_source_remove(c->timer);
    RET();
}

static plugin_class class = {
    .count       = 0,
    .type        = "battery",
    .name        = "battery usage",
    .version     = "1.1",
    .description = "Display battery usage",
    .priv_size   = sizeof(battery_priv),
    .constructor = battery_constructor,
    .destructor  = battery_destructor,
};

static plugin_class *class_ptr = (plugin_class *) &class;
