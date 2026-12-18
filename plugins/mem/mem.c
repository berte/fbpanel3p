#include <time.h>
#include <sys/time.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "panel.h"
#include "misc.h"
#include "plugin.h"

//#define DEBUGPRN
#include "dbg.h"

#define MEM_UPDATE_MS 3000


typedef struct
{
    plugin_instance plugin;
    GtkWidget *mem_pb;
    GtkWidget *swap_pb;
    GtkWidget *box;
    int timer;
    int show_swap;
} mem_priv;

typedef struct
{
    char *name;
    gulong val;
    int valid;
} mem_type_t;

typedef struct
{
    struct
    {
        gulong total;
        gulong used;
    } mem;
    struct
    {
        gulong total;
        gulong used;
    } swap;
} stats_t;

static stats_t stats;

#if defined __linux__
#undef MT_ADD
#define MT_ADD(x) MT_ ## x,
enum {
#include "mt.h"
    MT_NUM
};

#undef MT_ADD
#define MT_ADD(x) { #x, 0, 0 },
mem_type_t mt[] =
{
#include "mt.h"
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

static void
mem_usage()
{
    FILE *fp;
    char buf[MEMINFO_LINE_SIZE];
    int i;

    fp = fopen("/proc/meminfo", "r");
    if (!fp)
        return;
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
  
    stats.mem.total = mt[MT_MemTotal].val;
    stats.mem.used = mt[MT_MemTotal].val -(mt[MT_MemFree].val +
        mt[MT_Buffers].val + mt[MT_Cached].val + mt[MT_Slab].val);
    stats.swap.total = mt[MT_SwapTotal].val;
    stats.swap.used = mt[MT_SwapTotal].val - mt[MT_SwapFree].val;
}
#elif defined(__FreeBSD__) || defined(__NetBSD__)
#include "bsd.h"

static void
mem_usage(void)
{
    MemoryStats m;
    if (!memory_stats(&m))
        return;
    stats.mem.total = m.total;
    stats.mem.used = m.used;
    stats.swap.total = m.swap_total;
    stats.swap.used = m.swap_used;
}
#else
static void
mem_usage()
{
   
}
#endif

static gboolean
mem_update(mem_priv *mem)
{
    gdouble mu, su;
    
    ENTER;
    mu = su = 0;
    bzero(&stats, sizeof(stats));
    mem_usage();
    if (stats.mem.total)
        mu = (gdouble) stats.mem.used / (gdouble) stats.mem.total;
    if (stats.swap.total)
        su = (gdouble) stats.swap.used / (gdouble) stats.swap.total;
    g_autofree char *str = g_strdup_printf(
        "<b>Mem:</b> %d%%, %lu MB of %lu MB\n"
        "<b>Swap:</b> %d%%, %lu MB of %lu MB",
        (int)(mu * 100), stats.mem.used / KIB_PER_MIB, stats.mem.total / KIB_PER_MIB,
        (int)(su * 100), stats.swap.used / KIB_PER_MIB, stats.swap.total / KIB_PER_MIB);
    DBG("%s\n", str);
    gtk_widget_set_tooltip_markup(mem->plugin.pwid, str);
    gtk_level_bar_set_value (GTK_LEVEL_BAR(mem->mem_pb), mu);
    if (mem->show_swap)
        gtk_level_bar_set_value (GTK_LEVEL_BAR(mem->swap_pb), su);
    RET(TRUE);
}


static void
mem_destructor(plugin_instance *p)
{
    mem_priv *mem = (mem_priv *)p;

    ENTER;
    if (mem->timer)
        g_source_remove(mem->timer);
    gtk_widget_destroy(mem->box);
    RET();
}

static int
mem_constructor(plugin_instance *p)
{
    mem_priv *mem;
    gint w, h;
    GtkOrientation o;

    ENTER;
    mem = (mem_priv *) p;
    XCG(p->xc, "ShowSwap", &mem->show_swap, enum, bool_enum);
    mem->box = gtk_box_new(p->panel->orientation, 0);
    gtk_container_set_border_width (GTK_CONTAINER (mem->box), 0);

    if (p->panel->orientation == GTK_ORIENTATION_HORIZONTAL)
    {
        o = GTK_ORIENTATION_VERTICAL;
        w = MEMORY_BAR_PX;
        h = 0;
    }
    else
    {
        o = GTK_ORIENTATION_HORIZONTAL;
        w = 0;
        h = MEMORY_BAR_PX;
    }  
    mem->mem_pb = gtk_level_bar_new();
    gtk_box_pack_start(GTK_BOX(mem->box), mem->mem_pb, FALSE, FALSE, 0);
    gtk_orientable_set_orientation(GTK_ORIENTABLE(mem->mem_pb), o);
    gtk_level_bar_set_inverted(GTK_LEVEL_BAR(mem->mem_pb), o == GTK_ORIENTATION_VERTICAL);
    gtk_widget_set_size_request(mem->mem_pb, w, h);

    if (mem->show_swap)
    {
        mem->swap_pb = gtk_level_bar_new();
        gtk_box_pack_start(GTK_BOX(mem->box), mem->swap_pb, FALSE, FALSE, 0);
        gtk_orientable_set_orientation(GTK_ORIENTABLE(mem->swap_pb), o);
        gtk_level_bar_set_inverted(GTK_LEVEL_BAR(mem->swap_pb), o == GTK_ORIENTATION_VERTICAL);
        gtk_widget_set_size_request(mem->swap_pb, w, h);
    }

    gtk_widget_show_all(mem->box);
    gtk_container_add(GTK_CONTAINER(p->pwid), mem->box);
    mem_update(mem);
    mem->timer = g_timeout_add(MEM_UPDATE_MS, (GSourceFunc) mem_update, (gpointer)mem);
    RET(1);
}

static plugin_class class = {
    .fname       = NULL,
    .count       = 0,
    .type        = "mem",
    .name        = "Memory Monitor",
    .version     = "1.0",
    .description = "Show memory usage",
    .priv_size   = sizeof(mem_priv),

    .constructor = mem_constructor,
    .destructor  = mem_destructor,
};
static plugin_class *class_ptr = (plugin_class *) &class;
