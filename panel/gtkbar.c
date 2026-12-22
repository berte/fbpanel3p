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
#include <gtk/gtk.h>
#include "gtkbar.h"

G_DEFINE_TYPE(GtkBar, gtk_bar, GTK_TYPE_FIXED)

static void
bar_grid(GtkBar *bar, GList *children, gint *rows, gint *cols)
{
    int count = 0;
    for (GList *l = children; l; l = l->next)
        if (gtk_widget_get_visible(l->data))
            count++;
    int dim = MIN(bar->dimension, count);
    int length = dim ? (count + dim - 1) / dim : 0;
    *rows = bar->orient == GTK_ORIENTATION_HORIZONTAL ? dim : length;
    *cols = bar->orient == GTK_ORIENTATION_HORIZONTAL ? length : dim;
}

static void
bar_measure(GtkWidget *widget, GtkOrientation axis, gint *minimum, gint *natural)
{
    GtkBar *bar = GTK_BAR(widget);
    GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
    int rows, cols;
    bar_grid(bar, children, &rows, &cols);
    g_list_free(children);
    int count = axis == GTK_ORIENTATION_HORIZONTAL ? cols : rows;
    int size = axis == GTK_ORIENTATION_HORIZONTAL ? bar->child_width : bar->child_height;
    *natural = count * size + MAX(0, count - 1) * bar->spacing;
    *minimum = axis == bar->orient ? MIN(*natural, size) : *natural;
}

static void
bar_width(GtkWidget *widget, gint *minimum, gint *natural)
{
    bar_measure(widget, GTK_ORIENTATION_HORIZONTAL, minimum, natural);
}

static void
bar_height(GtkWidget *widget, gint *minimum, gint *natural)
{
    bar_measure(widget, GTK_ORIENTATION_VERTICAL, minimum, natural);
}

static void
bar_allocate(GtkWidget *widget, GtkAllocation *a)
{
    GtkBar *bar = GTK_BAR(widget);
    GList *children = gtk_container_get_children(GTK_CONTAINER(widget));
    int rows, cols, i = 0;
    gtk_widget_set_allocation(widget, a);
    bar_grid(bar, children, &rows, &cols);
    for (GList *l = children; l; l = l->next) {
        if (!gtk_widget_get_visible(l->data))
            continue;
        GtkAllocation child;
        child.width = CLAMP((a->width - (cols-1) * bar->spacing) / cols, 1, bar->child_width);
        child.height = CLAMP((a->height - (rows-1) * bar->spacing) / rows, 1, bar->child_height);
        child.x = a->x + (i % cols) * (child.width + bar->spacing);
        child.y = a->y + (i / cols) * (child.height + bar->spacing);
        gtk_widget_size_allocate(l->data, &child);
        i++;
    }
    g_list_free(children);
}

static void
gtk_bar_class_init(GtkBarClass *klass)
{
    GtkWidgetClass *widget = GTK_WIDGET_CLASS(klass);
    widget->get_preferred_width = bar_width;
    widget->get_preferred_height = bar_height;
    widget->size_allocate = bar_allocate;
}

static void
gtk_bar_init(GtkBar *bar)
{
    bar->dimension = 1;
}

GtkWidget *
gtk_bar_new(GtkOrientation orient, gint spacing, gint child_height, gint child_width)
{
    GtkBar *bar = g_object_new(GTK_TYPE_BAR, NULL);
    bar->spacing = MAX(0, spacing);
    bar->orient = orient;
    bar->child_width = MAX(1, child_width);
    bar->child_height = MAX(1, child_height);
    return GTK_WIDGET(bar);
}

void
gtk_bar_set_dimension(GtkBar *bar, gint dimension)
{
    dimension = MAX(1, dimension);
    if (bar->dimension != dimension) {
        bar->dimension = dimension;
        gtk_widget_queue_resize(GTK_WIDGET(bar));
    }
}

gint
gtk_bar_get_dimension(GtkBar *bar)
{
    return bar->dimension;
}
