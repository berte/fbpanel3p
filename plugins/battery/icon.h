/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_BATTERY_ICON_H
#define FBPANEL_BATTERY_ICON_H

#include <gio/gio.h>

#define BATTERY_FULL_PERCENT 100
#define BATTERY_ICON_STEP 10

static inline GIcon *
battery_icon(guint64 percent, gboolean charging, gboolean present)
{
    guint level = MIN(percent, BATTERY_FULL_PERCENT);
    const char *state = "";
    GIcon *icon;

    level -= level % BATTERY_ICON_STEP;
    if (charging)
        state = level == BATTERY_FULL_PERCENT ? "-charged" : "-charging";

    g_autofree char *name = g_strdup_printf("battery-level-%u%s-symbolic", level, state);
    icon = g_themed_icon_new(present ? name : "battery-missing-symbolic");
    if (present && charging)
        g_themed_icon_append_name(G_THEMED_ICON(icon), "battery-charging-symbolic");
    g_themed_icon_append_name(G_THEMED_ICON(icon), "battery-symbolic");
    g_themed_icon_append_name(G_THEMED_ICON(icon), "battery");
    return icon;
}

#endif
