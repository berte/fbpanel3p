/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_BSD_MEMORY_H
#define FBPANEL_BSD_MEMORY_H

#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>
#ifdef __NetBSD__
#include <uvm/uvm_extern.h>
#else
#include <sys/param.h>
#include <vm/vm_param.h>
#endif

typedef struct {
    guint64 total, used, swap_total, swap_used;
} MemoryStats;

static gboolean memory_stats(MemoryStats *stats)
{
    guint64 page_kib = getpagesize() / BYTES_PER_KIB;
#ifdef __NetBSD__
    struct uvmexp_sysctl vm;
    int mib[] = { CTL_VM, VM_UVMEXP2 };
    size_t len = sizeof(vm);

    if (sysctl(mib, G_N_ELEMENTS(mib), &vm, &len, NULL, 0))
        return FALSE;
    stats->total = vm.npages * page_kib;
    stats->used = (vm.npages - vm.free - vm.inactive) * page_kib;
    stats->swap_total = vm.swpages * page_kib;
    stats->swap_used = vm.swpginuse * page_kib;
#else
    unsigned int pages, free_pages, inactive;
    size_t len = sizeof(pages);

    if (sysctlbyname("vm.stats.vm.v_page_count", &pages, &len, NULL, 0) ||
        sysctlbyname("vm.stats.vm.v_free_count", &free_pages, &len, NULL, 0) ||
        sysctlbyname("vm.stats.vm.v_inactive_count", &inactive, &len, NULL, 0))
        return FALSE;
    stats->total = pages * page_kib;
    stats->used = (pages - free_pages - inactive) * page_kib;
    stats->swap_total = stats->swap_used = 0;

    int mib[CTL_MAXNAME];
    size_t count = G_N_ELEMENTS(mib) - 1;
    if (sysctlnametomib("vm.swap_info", mib, &count))
        return TRUE;
    for (int i = 0; ; i++) {
        struct xswdev swap;
        len = sizeof(swap);
        mib[count] = i;
        if (sysctl(mib, count + 1, &swap, &len, NULL, 0) ||
            swap.xsw_version != XSWDEV_VERSION)
            break;
        stats->swap_total += swap.xsw_nblks * page_kib;
        stats->swap_used += swap.xsw_used * page_kib;
    }
#endif
    return TRUE;
}

#endif
