/* SPDX-License-Identifier: GPL-2.0-only */

/*
 * mem usage plugin to fbpanel
 *
 * Licence: GPLv2
 * 
 * bercik-rrp@users.sf.net
 */

#include "../chart/chart.h"
#include <stdlib.h>
#include <string.h>

//#define DEBUGPRN
#include "dbg.h"

#define CHECK_PERIOD   2 /* second */

typedef struct {
    chart_priv chart;
    int timer;
    gulong max;
    gchar *colors[2];
} mem2_priv;

static chart_class *k;

static void mem2_destructor(plugin_instance *p);

typedef struct {
    char *name;
    gulong val;
    int valid;
} mem_type_t;


#if defined __linux__
#undef MT_ADD
#define MT_ADD(x) MT_ ## x,
enum {
#include "../mem/mt.h"
    MT_NUM
};

#undef MT_ADD
#define MT_ADD(x) { #x, 0, 0 },
mem_type_t mt[] =
{
#include "../mem/mt.h"
};

static gboolean
mt_match(char *buf, mem_type_t *m)
{
    gulong val;
    int len;

    len = strlen(m->name);
    if (strncmp(buf, m->name, len))
        return FALSE;
    if (sscanf(buf + len + 1, "%lu", &val) != 1)
        return FALSE;
    m->val = val;
    m->valid = 1;
    DBG("%s: %lu\n", m->name, val);
    return TRUE;
}

static int
mem_usage(mem2_priv *c)
{
    FILE *fp;
    char buf[MEMINFO_LINE_SIZE];
    long unsigned int total[2];
    float total_r[2];
    int i;

    fp = fopen("/proc/meminfo", "r");
    if (!fp)
        RET(FALSE);;
    for (i = 0; i < MT_NUM; i++)
    {
        mt[i].valid = 0;
        mt[i].val = 0;
    }

    while ((fgets(buf, sizeof(buf), fp)) != NULL)
    {
        for (i = 0; i < MT_NUM; i++)
        {
            if (!mt[i].valid && mt_match(buf, mt + i))
                break;
        }
    }
    fclose(fp);

    total[0] = (float)(mt[MT_MemTotal].val -(mt[MT_MemFree].val +
        mt[MT_Buffers].val + mt[MT_Cached].val + mt[MT_Slab].val));
    total[1] = (float)(mt[MT_SwapTotal].val - mt[MT_SwapFree].val);
    total_r[0] = (float)total[0] / mt[MT_MemTotal].val;
    total_r[1] = mt[MT_SwapTotal].val ? (float)total[1] / mt[MT_SwapTotal].val : 0;

    g_autofree char *tip = g_strdup_printf(
        "<b>Mem:</b> %d%%, %lu MB of %lu MB\n"
        "<b>Swap:</b> %d%%, %lu MB of %lu MB",
        (int)(total_r[0] * 100), total[0] / KIB_PER_MIB, mt[MT_MemTotal].val / KIB_PER_MIB,
        (int)(total_r[1] * 100), total[1] / KIB_PER_MIB, mt[MT_SwapTotal].val / KIB_PER_MIB);

    k->add_tick(&c->chart, total_r);
    gtk_widget_set_tooltip_markup(((plugin_instance *)c)->pwid, tip);
    RET(TRUE);

}
#elif defined(__FreeBSD__) || defined(__NetBSD__)
#include "../mem/bsd.h"

static int
mem_usage(mem2_priv *c)
{
    MemoryStats m;
    if (!memory_stats(&m))
        return TRUE;
    float load[] = {
        m.total ? (float)m.used / m.total : 0,
        m.swap_total ? (float)m.swap_used / m.swap_total : 0
    };
    k->add_tick(&c->chart, load);
    g_autofree char *tip = g_strdup_printf("<b>Mem:</b> %d%%\n<b>Swap:</b> %d%%",
        (int)(load[0] * 100), (int)(load[1] * 100));
    gtk_widget_set_tooltip_markup(((plugin_instance *)c)->pwid, tip);
    return TRUE;
}
#else
static int
mem_usage(mem2_priv *c)
{
    return FALSE;
}
#endif

static int
mem2_constructor(plugin_instance *p)
{
    mem2_priv *c;

    if (!(k = class_get("chart")))
        RET(0);
    if (!PLUGIN_CLASS(k)->constructor(p))
        RET(0);
    c = (mem2_priv *) p;

    c->colors[0] = "red";
    c->colors[1] = NULL;
    XCG(p->xc, "MemColor", &c->colors[0], str);
    XCG(p->xc, "SwapColor", &c->colors[1], str);

    if (c->colors[1] == NULL) {
        k->set_rows(&c->chart, 1, c->colors);
    } else {
        k->set_rows(&c->chart, 2, c->colors);
    }
    gtk_widget_set_tooltip_markup(((plugin_instance *)c)->pwid,
        "<b>Memory</b>");
    mem_usage(c);
    c->timer = g_timeout_add(CHECK_PERIOD * MS_PER_SECOND,
        (GSourceFunc) mem_usage, (gpointer) c);
    RET(1);
}


static void
mem2_destructor(plugin_instance *p)
{
    mem2_priv *c = (mem2_priv *) p;

    ENTER;
    if (c->timer)
        g_source_remove(c->timer);
    PLUGIN_CLASS(k)->destructor(p);
    class_put("chart");
    RET();
}


static plugin_class class = {
    .fname       = NULL,
    .count       = 0,
    .type        = "mem2",
    .name        = "Chart Memory Monitor",
    .version     = "1.0",
    .description = "Show memory usage as chart",
    .priv_size   = sizeof(mem2_priv),

    .constructor = mem2_constructor,
    .destructor  = mem2_destructor,
};
static plugin_class *class_ptr = (plugin_class *) &class;
