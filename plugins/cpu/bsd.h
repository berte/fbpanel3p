/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_BSD_CPU_H
#define FBPANEL_BSD_CPU_H

#include <sys/types.h>
#include <sys/sysctl.h>
#ifdef __NetBSD__
#include <sys/sched.h>
typedef uint64_t cpu_tick;
#else
#include <sys/resource.h>
typedef long cpu_tick;
#endif

static gboolean cpu_ticks(cpu_tick ticks[CPUSTATES])
{
    size_t len = sizeof(cpu_tick) * CPUSTATES;
    return sysctlbyname("kern.cp_time", ticks, &len, NULL, 0) == 0 &&
        len == sizeof(cpu_tick) * CPUSTATES;
}

#endif
