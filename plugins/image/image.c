#include <stdlib.h>

#include <gdk-pixbuf/gdk-pixbuf.h>

#include "panel.h"
#include "misc.h"
#include "plugin.h"

//#define DEBUGPRN
#include "dbg.h"


static int
image_constructor(plugin_instance *p)
{
    gchar *name = NULL, *icon = NULL, *tooltip = NULL;
    XCG(p->xc, "image", &name, str);
    XCG(p->xc, "icon", &icon, str);
    XCG(p->xc, "tooltip", &tooltip, str);
    g_autofree gchar *file = expand_tilda(name);
    int size = p->panel->max_elem_height;
    gboolean row = p->panel->orientation == GTK_ORIENTATION_HORIZONTAL;
    GtkWidget *image = fb_image_new(icon, file, row ? -1 : size, row ? size : -1);
    gtk_container_add(GTK_CONTAINER(p->pwid), image);
    if (tooltip)
        gtk_widget_set_tooltip_markup(p->pwid, tooltip);
    return 1;
}

static void
image_destructor(plugin_instance *p)
{
}

static plugin_class class = {
    .count       = 0,
    .type        = "image",
    .name        = "Show Image",
    .version     = "1.0",
    .description = "Display Image and Tooltip",
    .priv_size   = sizeof(plugin_instance),

    .constructor = image_constructor,
    .destructor  = image_destructor,
};
static plugin_class *class_ptr = (plugin_class *) &class;
