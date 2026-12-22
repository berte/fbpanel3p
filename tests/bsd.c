/* SPDX-License-Identifier: GPL-2.0-only */

/* Check the counters shared by the GTK 3 plugins and GTK 4 monitors. */
#include <glib.h>
#include "../panel/defaults.h"
#include "../plugins/cpu/bsd.h"
#include "../plugins/mem/bsd.h"
#include "../plugins/net/interface.h"

int main(void)
{
    cpu_tick ticks[CPUSTATES];
    MemoryStats mem;
    guint64 tx, rx;
    g_autofree char *iface = network_interface("auto");

    if (!cpu_ticks(ticks)) {
        g_printerr("Cannot read kern.cp_time\n");
        return 1;
    }
    if (!memory_stats(&mem) || !mem.total || mem.used > mem.total ||
        mem.swap_used > mem.swap_total) {
        g_printerr("Invalid memory counters\n");
        return 1;
    }
    if (!network_bytes(iface, &tx, &rx)) {
        g_printerr("Cannot read counters for %s\n", iface);
        return 1;
    }
    g_print("CPU idle ticks %" G_GUINT64_FORMAT "\n", (guint64)ticks[CP_IDLE]);
    g_print("Memory %" G_GUINT64_FORMAT " of %" G_GUINT64_FORMAT " KiB\n",
        mem.used, mem.total);
    g_print("%s sent %" G_GUINT64_FORMAT " received %" G_GUINT64_FORMAT " bytes\n",
        iface, tx, rx);
    return 0;
}
