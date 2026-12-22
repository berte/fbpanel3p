/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_INTERFACE_H
#define FBPANEL_INTERFACE_H

#include <glib.h>
#include <string.h>

#if defined(__FreeBSD__) || defined(__NetBSD__)
#include <sys/types.h>
#include <sys/socket.h>
#include <net/if.h>
#include <ifaddrs.h>

static gboolean network_bytes(const char *iface, guint64 *tx, guint64 *rx)
{
    struct ifaddrs *list;
    gboolean found = FALSE;

    if (getifaddrs(&list))
        return FALSE;
    for (struct ifaddrs *a = list; a; a = a->ifa_next) {
        if (!a->ifa_addr || a->ifa_addr->sa_family != AF_LINK ||
            !a->ifa_data || strcmp(a->ifa_name, iface))
            continue;
        const struct if_data *data = (const struct if_data *)a->ifa_data;
        *tx = data->ifi_obytes;
        *rx = data->ifi_ibytes;
        found = TRUE;
        break;
    }
    freeifaddrs(list);
    return found;
}
#endif

static char *network_interface(const char *iface)
{
    if (iface && *iface && g_ascii_strcasecmp(iface, "auto") &&
        (g_strcmp0(iface, "eth0") || g_file_test("/sys/class/net/eth0", G_FILE_TEST_EXISTS)))
        return g_strdup(iface);
#if defined(__FreeBSD__) || defined(__NetBSD__)
    struct ifaddrs *list;
    char *name = NULL;
    if (getifaddrs(&list) == 0) {
        for (struct ifaddrs *a = list; a; a = a->ifa_next) {
            if (a->ifa_addr && a->ifa_addr->sa_family == AF_LINK &&
                (a->ifa_flags & IFF_UP) && !(a->ifa_flags & IFF_LOOPBACK)) {
                name = g_strdup(a->ifa_name);
                break;
            }
        }
        freeifaddrs(list);
    }
    return name ? name : g_strdup("lo0");
#else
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
#endif
}

#endif
