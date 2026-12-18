
/*
 * A little bug fixed by Mykola <mykola@2ka.mipt.ru>:)
 * FreeBSD support is added by Eygene Ryabinkin <rea-fbsd@codelabs.ru>
 */

#include "../chart/chart.h"
#include "interface.h"
#include <stdlib.h>
#include <string.h>

#define NETDEV_LINE_SIZE 256
#define DEFAULT_RX_KIB_S 120
#define DEFAULT_TX_KIB_S 12

//#define DEBUGPRN
#include "dbg.h"

#define CHECK_PERIOD   2 /* second */

struct net_stat {
    gulong tx, rx;
};

typedef struct {
    chart_priv chart;
    struct net_stat net_prev;
    int timer;
    char *iface;
    gint max_tx;
    gint max_rx;
    gulong max;
    gchar *colors[2];
} net_priv;

static chart_class *k;


static void net_destructor(plugin_instance *p);


#if defined __linux__

static int
net_get_load_real(net_priv *c, struct net_stat *net)
{
    FILE *stat;
    char buf[NETDEV_LINE_SIZE], *s = NULL;

    stat = fopen("/proc/net/dev", "r");
    if(!stat)
        return -1;
    /* Skip the two header lines in /proc/net/dev. */
    if (!fgets(buf, sizeof(buf), stat) || !fgets(buf, sizeof(buf), stat)) {
        fclose(stat);
        return -1;
    }

    while (!s && !feof(stat) && fgets(buf, sizeof(buf), stat))
        s = g_strrstr(buf, c->iface);
    fclose(stat);
    if (!s)
        return -1;
    s = g_strrstr(s, ":");
    if (!s)
        return -1;
    s++;
    if (sscanf(s,
            "%lu  %*d     %*d  %*d  %*d  %*d   %*d        %*d       %lu",
            &net->rx, &net->tx)!= 2) {
        DBG("can't read %s statistics\n", c->iface);
        return -1;
    }
    return 0;
}

#elif defined(__FreeBSD__) || defined(__NetBSD__)
static int
net_get_load_real(net_priv *c, struct net_stat *net)
{
    guint64 tx, rx;
    if (!network_bytes(c->iface, &tx, &rx))
        return -1;
    net->tx = tx;
    net->rx = rx;
    return 0;
}
#endif

static int
net_get_load(net_priv *c)
{
    struct net_stat net, net_diff;
    float total[2];

    ENTER;
    memset(&net, 0, sizeof(net));
    memset(&net_diff, 0, sizeof(net_diff));
    memset(&total, 0, sizeof(total));

    if (net_get_load_real(c, &net))
        goto end;

    net_diff.tx = ((net.tx - c->net_prev.tx) / BYTES_PER_KIB) / CHECK_PERIOD;
    net_diff.rx = ((net.rx - c->net_prev.rx) / BYTES_PER_KIB) / CHECK_PERIOD;

    c->net_prev = net;
    total[0] = (float)(net_diff.tx) / c->max;
    total[1] = (float)(net_diff.rx) / c->max;

end:
    DBG("%f %f %ul %ul\n", total[0], total[1], net_diff.tx, net_diff.rx);
    k->add_tick(&c->chart, total);
    g_autofree char *buf = g_strdup_printf("<b>%s:</b>\nD %lu Kbs, U %lu Kbs",
        c->iface, net_diff.rx, net_diff.tx);
    gtk_widget_set_tooltip_markup(((plugin_instance *)c)->pwid, buf);
    RET(TRUE);
}

static int
net_constructor(plugin_instance *p)
{
    net_priv *c;

    if (!(k = class_get("chart")))
        RET(0);
    if (!PLUGIN_CLASS(k)->constructor(p))
        RET(0);
    c = (net_priv *) p;

    c->iface = "eth0";
    c->max_rx = DEFAULT_RX_KIB_S;
    c->max_tx = DEFAULT_TX_KIB_S;
    c->colors[0] = "violet";
    c->colors[1] = "blue";
    XCG(p->xc, "interface", &c->iface, str);
    c->iface = network_interface(c->iface);
    XCG(p->xc, "RxLimit", &c->max_rx, int);
    XCG(p->xc, "TxLimit", &c->max_tx, int);
    XCG(p->xc, "TxColor", &c->colors[0], str);
    XCG(p->xc, "RxColor", &c->colors[1], str);

    c->max = c->max_rx + c->max_tx;
    k->set_rows(&c->chart, 2, c->colors);
    gtk_widget_set_tooltip_markup(((plugin_instance *)c)->pwid, "<b>Net</b>");
    net_get_load(c);
    c->timer = g_timeout_add(CHECK_PERIOD * MS_PER_SECOND,
        (GSourceFunc) net_get_load, (gpointer) c);
    RET(1);
}


static void
net_destructor(plugin_instance *p)
{
    net_priv *c = (net_priv *) p;

    ENTER;
    if (c->timer)
        g_source_remove(c->timer);
    g_free(c->iface);
    PLUGIN_CLASS(k)->destructor(p);
    class_put("chart");
    RET();
}


static plugin_class class = {
    .count       = 0,
    .type        = "net",
    .name        = "Net usage",
    .version     = "1.0",
    .description = "Display net usage",
    .priv_size   = sizeof(net_priv),

    .constructor = net_constructor,
    .destructor  = net_destructor,
};
static plugin_class *class_ptr = (plugin_class *) &class;
