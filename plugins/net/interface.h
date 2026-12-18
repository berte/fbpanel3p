#ifndef FBPANEL_INTERFACE_H
#define FBPANEL_INTERFACE_H

#include <glib.h>
#include <string.h>

static char *network_interface(const char *iface)
{
    if (iface && *iface && g_ascii_strcasecmp(iface, "auto") &&
        (g_strcmp0(iface, "eth0") || g_file_test("/sys/class/net/eth0", G_FILE_TEST_EXISTS)))
        return g_strdup(iface);
    g_autofree char *routes = NULL;
    if (g_file_get_contents("/proc/net/route", &routes, NULL, NULL)) {
        g_auto(GStrv) lines = g_strsplit(routes, "\n", -1);
        for (char **l = lines; *l; l++) {
            /* /proc/net/route starts with the interface and destination. */
            char *name = g_strstrip(*l);
            char *dest = strpbrk(name, " \t");
            if (!dest)
                continue;
            *dest++ = '\0';
            dest += strspn(dest, " \t");
            dest[strcspn(dest, " \t")] = '\0';
            if (!strcmp(dest, "00000000"))
                return g_strdup(name);
        }
    }
    return g_strdup("eth0");
}

#endif
