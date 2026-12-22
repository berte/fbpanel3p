/* SPDX-License-Identifier: LGPL-2.0-or-later */

/* GTK - The GIMP Toolkit
 * Copyright (C) 1995-1997 Peter Mattis, Spencer Kimball and Josh MacDonald
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the
 * Free Software Foundation, Inc., 59 Temple Place - Suite 330,
 * Boston, MA 02111-1307, USA.
 */

/*
 * Modified by the GTK+ Team and others 1997-2000.  See the AUTHORS
 * file for a list of people on the GTK+ Team.  See the ChangeLog
 * files for a list of changes.  These files are distributed with
 * GTK+ at ftp://ftp.gtk.org/pub/gtk/.
 */

#include "gtkbgbox.h"

typedef struct {
    FbBg *bg;
    GdkRGBA tint;
    int type;
} GtkBgboxPrivate;

G_DEFINE_TYPE_WITH_PRIVATE(GtkBgbox, gtk_bgbox, GTK_TYPE_EVENT_BOX)

static gboolean
gtk_bgbox_draw(GtkWidget *widget, cairo_t *cr)
{
    GtkBgboxPrivate *priv = gtk_bgbox_get_instance_private(GTK_BGBOX(widget));
    int width = gtk_widget_get_allocated_width(widget);
    int height = gtk_widget_get_allocated_height(widget);

    if (priv->type == BG_STYLE || priv->type == BG_ROOT)
        gtk_render_background(gtk_widget_get_style_context(gtk_widget_get_toplevel(widget)),
            cr, 0, 0, width, height);
    if (priv->type == BG_ROOT) {
        int x, y;
        int scale = gtk_widget_get_scale_factor(widget);
        gdk_window_get_origin(gtk_widget_get_window(widget), &x, &y);
        cairo_save(cr);
        cairo_scale(cr, 1.0 / scale, 1.0 / scale);
        fb_bg_paint(priv->bg, cr, x * scale, y * scale);
        gdk_cairo_set_source_rgba(cr, &priv->tint);
        cairo_paint(cr);
        cairo_restore(cr);
    }
    return GTK_WIDGET_CLASS(gtk_bgbox_parent_class)->draw(widget, cr);
}

static void
gtk_bgbox_dispose(GObject *object)
{
    GtkBgboxPrivate *priv = gtk_bgbox_get_instance_private(GTK_BGBOX(object));
    g_clear_object(&priv->bg);
    G_OBJECT_CLASS(gtk_bgbox_parent_class)->dispose(object);
}

static void
gtk_bgbox_class_init(GtkBgboxClass *klass)
{
    GTK_WIDGET_CLASS(klass)->draw = gtk_bgbox_draw;
    G_OBJECT_CLASS(klass)->dispose = gtk_bgbox_dispose;
}

static void
gtk_bgbox_init(GtkBgbox *box)
{
    GtkBgboxPrivate *priv = gtk_bgbox_get_instance_private(box);
    priv->type = BG_STYLE;
}

GtkWidget *
gtk_bgbox_new(void)
{
    return g_object_new(GTK_TYPE_BGBOX, NULL);
}

void
gtk_bgbox_set_background(GtkWidget *widget, int type, guint32 tint, gint alpha)
{
    GtkBgboxPrivate *priv = gtk_bgbox_get_instance_private(GTK_BGBOX(widget));
    priv->type = type;
    priv->tint.red = ((tint >> 16) & 255) / 255.0;
    priv->tint.green = ((tint >> 8) & 255) / 255.0;
    priv->tint.blue = (tint & 255) / 255.0;
    priv->tint.alpha = CLAMP(alpha, 0, 255) / 255.0;
    if (type == BG_ROOT && !priv->bg) {
        priv->bg = fb_bg_get_for_display();
        g_signal_connect_object(priv->bg, "changed", G_CALLBACK(gtk_widget_queue_draw),
            widget, G_CONNECT_SWAPPED);
    }
    gtk_widget_queue_draw(widget);
}
