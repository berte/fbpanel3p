/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_NETICON_H
#define FBPANEL_NETICON_H

#include <gdk-pixbuf/gdk-pixbuf.h>

/* _NET_WM_ICON contains a sequence of width, height and ARGB pixels. */
static inline GdkPixbuf *
net_icon(const unsigned long *data, gsize length, int width, int height)
{
    const unsigned long *best = NULL;
    guint bw = 0, bh = 0;
    guint score = G_MAXUINT;
    while (length >= 2) {
        gulong w = data[0], h = data[1];
        length -= 2;
        data += 2;
        if (!w || !h || w > length / h)
            break;
        if (w <= G_MAXINT / 4 && h <= G_MAXINT / 4) {
            guint distance = ABS((int)w - width) + ABS((int)h - height);
            if (distance < score) {
                score = distance;
                best = data;
                bw = w;
                bh = h;
                if (!score)
                    break;
            }
        }
        length -= w * h;
        data += w * h;
    }
    if (!best)
        return NULL;
    GdkPixbuf *icon = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, bw, bh);
    if (!icon)
        return NULL;
    guchar *pixels = gdk_pixbuf_get_pixels(icon);
    for (gsize i = 0; i < (gsize)bw * bh; i++) {
        guint32 argb = best[i];
        *pixels++ = argb >> 16;
        *pixels++ = argb >> 8;
        *pixels++ = argb;
        *pixels++ = argb >> 24;
    }
    if (bw == width && bh == height)
        return icon;
    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(icon, width, height, GDK_INTERP_BILINEAR);
    g_object_unref(icon);
    return scaled;
}

#endif
