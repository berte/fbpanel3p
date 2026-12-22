#include "../plugins/genmon/format.h"
#include "../plugins/net/interface.h"
#include "fbpanel.h"

/* Keep one sample per pixel at the default chart width. */
#define CHART_SAMPLES CHART_DEFAULT_LENGTH_PX
#define SAMPLE_MS MS_PER_SECOND
#define BATTERY_UPDATE_MS 5000
#define POLL_LIMIT_SEC (G_TIME_SPAN_DAY / G_TIME_SPAN_SECOND)
#define DEFAULT_RATE_KIB_S 100
#define BATTERY_ICON_STEPS 8

#if defined(__FreeBSD__) || defined(__NetBSD__)
#include "../plugins/cpu/bsd.h"
#include "../plugins/mem/bsd.h"
#else
/* /proc/stat includes guest time in user and nice already. */
enum { CPU_USER, CPU_NICE, CPU_SYSTEM, CPU_IDLE, CPU_IOWAIT,
       CPU_IRQ, CPU_SOFTIRQ, CPU_STEAL, CPU_FIELDS };
#endif

typedef struct {
    GtkWidget *widget;
    xconf *config;
    const char *type;
    gboolean vertical;
    guint timer;
    gint64 last_time;
    guint64 previous[2];
    double history[2][CHART_SAMPLES];
    GdkRGBA colors[2];
    int cursor, rows;
    GtkWidget *bars[2];
    GSubprocess *process;
    char *interface;
} Monitor;

static void monitor_free(gpointer data)
{
    Monitor *m = data;
    if (m->timer)
        g_source_remove(m->timer);
    if (m->process) {
        g_subprocess_force_exit(m->process);
        g_object_unref(m->process);
    }
    g_free(m->interface);
    g_free(m);
}

static void graph(GtkDrawingArea *area, cairo_t *cr, int width, int height, gpointer data)
{
    Monitor *m = data;
    if (m->vertical) {
        cairo_translate(cr, width, 0);
        cairo_rotate(cr, G_PI_2);
        int swap = width;
        width = height;
        height = swap;
    }
    cairo_set_source_rgba(cr, .4, .4, .4, .10);
    cairo_paint(cr);
    for (int i = 0; i < CHART_SAMPLES; i++) {
        double y = height;
        for (int j = 0; j < m->rows; j++) {
            double val = m->history[j][(i + m->cursor) % CHART_SAMPLES] * height;
            y -= val;
            gdk_cairo_set_source_rgba(cr, &m->colors[j]);
            cairo_rectangle(cr, (double)i * width / CHART_SAMPLES, y, (double)width / CHART_SAMPLES, val);
            cairo_fill(cr);
        }
    }
}

static void memory(double *mem, double *swap)
{
#if defined(__FreeBSD__) || defined(__NetBSD__)
    MemoryStats m;
    if (!memory_stats(&m))
        return;
    *mem = m.total ? (double)m.used / m.total : 0;
    *swap = m.swap_total ? (double)m.swap_used / m.swap_total : 0;
#else
    g_autofree char *contents = NULL;
    if (!g_file_get_contents("/proc/meminfo", &contents, NULL, NULL))
        return;
    guint64 total = 0, avail = 0, stotal = 0, sfree = 0;
    g_auto(GStrv) lines = g_strsplit(contents, "\n", -1);
    for (char **line = lines; *line; line++) {
        if (sscanf(*line, "MemTotal: %" G_GUINT64_FORMAT, &total) == 1 ||
            sscanf(*line, "MemAvailable: %" G_GUINT64_FORMAT, &avail) == 1 ||
            sscanf(*line, "SwapTotal: %" G_GUINT64_FORMAT, &stotal) == 1)
            continue;
        if (sscanf(*line, "SwapFree: %" G_GUINT64_FORMAT, &sfree) == 1)
            break;
    }
    *mem = total ? 1.0 - (double)avail / total : 0;
    *swap = stotal ? 1.0 - (double)sfree / stotal : 0;
#endif
}

static double cpu(Monitor *m)
{
#if defined(__FreeBSD__) || defined(__NetBSD__)
    cpu_tick ticks[CPUSTATES];
    if (!cpu_ticks(ticks))
        return 0;
    guint64 total = 0, idle = ticks[CP_IDLE];
    for (int i = 0; i < CPUSTATES; i++)
        total += ticks[i];
#else
    g_autofree char *contents = NULL;
    if (!g_file_get_contents("/proc/stat", &contents, NULL, NULL))
        return 0;
    guint64 total = 0, idle = 0;
    char *cursor = contents + strlen("cpu");
    for (int i = 0; i < CPU_FIELDS; i++) {
        guint64 ticks = g_ascii_strtoull(cursor, &cursor, 10);
        total += ticks;
        if (i == CPU_IDLE || i == CPU_IOWAIT)
            idle += ticks;
    }
#endif
    double usage = total > m->previous[0] ?
        1.0 - (double)(idle - m->previous[1]) / (total - m->previous[0]) : 0;
    m->previous[0] = total;
    m->previous[1] = idle;
    return usage;
}

static gboolean read_number(const char *dir, const char *file, guint64 *n)
{
    g_autofree char *name = g_build_filename(dir, file, NULL);
    g_autofree char *text = NULL;
    if (!g_file_get_contents(name, &text, NULL, NULL))
        return FALSE;
    *n = g_ascii_strtoull(text, NULL, 10);
    return TRUE;
}

static void network(Monitor *m, double *values)
{
    gint64 now = g_get_monotonic_time();
    double rate[2] = {0};
    guint64 bytes[2];
#if defined(__FreeBSD__) || defined(__NetBSD__)
    if (!network_bytes(m->interface, &bytes[0], &bytes[1]))
        return;
#else
    g_autofree char *dir = g_build_filename("/sys/class/net", m->interface, "statistics", NULL);
    if (!read_number(dir, "tx_bytes", &bytes[0]) || !read_number(dir, "rx_bytes", &bytes[1]))
        return;
#endif
    for (int i = 0; i < 2; i++) {
        if (m->last_time && bytes[i] >= m->previous[i] && now > m->last_time)
            rate[i] = (bytes[i] - m->previous[i]) * (double)G_TIME_SPAN_SECOND /
                (now - m->last_time) / (double)BYTES_PER_KIB;
        m->previous[i] = bytes[i];
        values[i] = rate[i] / MAX(1, number(m->config, i ? "rxlimit" : "txlimit", DEFAULT_RATE_KIB_S));
    }
    m->last_time = now;
    g_autofree char *tip = g_strdup_printf("%s  ↑ %.1f KiB/s  ↓ %.1f KiB/s",
        m->interface, rate[0], rate[1]);
    gtk_widget_set_tooltip_text(m->widget, tip);
}

static void battery(Monitor *m)
{
    const char *base = "/sys/class/power_supply";
    g_autoptr(GDir) dir = g_dir_open(base, 0, NULL);
    const char *entry;
    while (dir && (entry = g_dir_read_name(dir))) {
        g_autofree char *path = g_build_filename(base, entry, NULL);
        g_autofree char *type_file = g_build_filename(path, "type", NULL);
        g_autofree char *type = NULL;
        guint64 n;
        if (!g_file_get_contents(type_file, &type, NULL, NULL) ||
            !equal(g_strstrip(type), "Battery") || !read_number(path, "capacity", &n))
            continue;
        g_autofree char *file = g_build_filename(path, "status", NULL);
        g_autofree char *status = NULL;
        g_file_get_contents(file, &status, NULL, NULL);
        if (status)
            g_strstrip(status);
        g_autofree char *icon = g_strdup_printf("battery_%s%u",
            equal(status, "Charging") ? "charging_" : "",
            (unsigned)MIN(n * BATTERY_ICON_STEPS / 100, BATTERY_ICON_STEPS));
        gtk_image_set_from_icon_name(GTK_IMAGE(m->widget), icon);
        g_autofree char *tip = g_strdup_printf("%s  %" G_GUINT64_FORMAT "%%  %s",
            entry, n, status ? status : "");
        gtk_widget_set_tooltip_text(m->widget, tip);
        return;
    }
    gtk_image_set_from_icon_name(GTK_IMAGE(m->widget), "battery_na");
    gtk_widget_set_tooltip_text(m->widget, "No battery");
}

static void command_done(GObject *source, GAsyncResult *result, gpointer data)
{
    GWeakRef *ref = data;
    g_autoptr(GtkWidget) label = g_weak_ref_get(ref);
    g_weak_ref_clear(ref);
    g_free(ref);
    g_autofree char *out = NULL;
    gboolean ok = g_subprocess_communicate_utf8_finish(G_SUBPROCESS(source), result, &out, NULL, NULL);
    if (!label)
        return;
    Monitor *m = g_object_get_data(G_OBJECT(label), "monitor");
    g_clear_object(&m->process);
    if (ok && out) {
        g_autofree char *markup = genmon_markup(value(m->config, "textfmt", NULL),
            value(m->config, "textsize", "medium"), value(m->config, "textcolor", "darkblue"),
            g_strchomp(out));
        gtk_label_set_markup(GTK_LABEL(label), markup);
    }
}

static gboolean sample(gpointer data)
{
    Monitor *m = data;
    double values[2] = {0};
    if (equal(m->type, "battery")) {
        battery(m);
        return G_SOURCE_CONTINUE;
    }
    if (equal(m->type, "genmon")) {
        if (!m->process) {
            m->process = g_subprocess_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE, NULL,
                "/bin/sh", "-c", value(m->config, "command", "date +%R"), NULL);
            if (m->process) {
                GWeakRef *ref = g_new0(GWeakRef, 1);
                g_weak_ref_init(ref, m->widget);
                g_subprocess_communicate_utf8_async(m->process, NULL, NULL, command_done, ref);
            }
        }
        return G_SOURCE_CONTINUE;
    }
    if (equal(m->type, "cpu")) {
        values[0] = cpu(m);
        g_autofree char *tip = g_strdup_printf("CPU %.1f%%", values[0] * 100);
        gtk_widget_set_tooltip_text(m->widget, tip);
    } else if (equal(m->type, "net")) {
        network(m, values);
    } else {
        memory(&values[0], &values[1]);
        g_autofree char *tip = g_strdup_printf("Memory %.1f%%\nSwap %.1f%%", values[0]*100, values[1]*100);
        gtk_widget_set_tooltip_text(m->widget, tip);
    }
    for (int i = 0; i < m->rows; i++) {
        m->history[i][m->cursor] = CLAMP(values[i], 0., 1.);
        if (m->bars[i])
            gtk_level_bar_set_value(GTK_LEVEL_BAR(m->bars[i]), m->history[i][m->cursor]);
    }
    m->cursor = (m->cursor + 1) % CHART_SAMPLES;
    gtk_widget_queue_draw(m->widget);
    return G_SOURCE_CONTINUE;
}

static GdkRGBA color(xconf *config, const char *key, const char *fallback)
{
    GdkRGBA result;
    if (!gdk_rgba_parse(&result, value(config, key, fallback)))
        gdk_rgba_parse(&result, fallback);
    return result;
}

GtkWidget *monitor_new(Panel *p, const char *type, xconf *config)
{
    Monitor *m = g_new0(Monitor, 1);
    m->type = type;
    m->config = config;
    m->vertical = !horizontal(p);
    int interval = SAMPLE_MS;
    if (equal(type, "genmon")) {
        m->widget = gtk_label_new(NULL);
        gtk_label_set_max_width_chars(GTK_LABEL(m->widget),
            number(config, "maxtextlength", GENMON_DEFAULT_CHARS));
        gtk_label_set_ellipsize(GTK_LABEL(m->widget), PANGO_ELLIPSIZE_END);
        interval = CLAMP(number(config, "pollingtime", 1), 1, POLL_LIMIT_SEC) * MS_PER_SECOND;
    } else if (equal(type, "battery")) {
        m->widget = gtk_image_new();
        gtk_image_set_pixel_size(GTK_IMAGE(m->widget), p->icon_size);
        interval = BATTERY_UPDATE_MS;
    } else if (equal(type, "mem")) {
        m->widget = gtk_box_new(p->orientation, 1);
        m->rows = flag(config, "showswap", FALSE) ? 2 : 1;
        for (int i = 0; i < m->rows; i++) {
            GtkWidget *bar = m->bars[i] = gtk_level_bar_new();
            gtk_orientable_set_orientation(GTK_ORIENTABLE(bar),
                horizontal(p) ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
            gtk_level_bar_set_inverted(GTK_LEVEL_BAR(bar), horizontal(p));
            request_length(p, bar, MEMORY_BAR_PX);
            gtk_box_append(GTK_BOX(m->widget), bar);
        }
    } else if (equal(type, "cpu") || equal(type, "net") || equal(type, "mem2")) {
        m->widget = gtk_drawing_area_new();
        request_length(p, m->widget, CHART_DEFAULT_LENGTH_PX);
        m->rows = equal(type, "cpu") ? 1 : 2;
        if (equal(type, "net")) {
            const char *iface = value(config, "interface", NULL);
            m->interface = network_interface(iface);
            m->colors[0] = color(config, "txcolor", "violet");
            m->colors[1] = color(config, "rxcolor", "blue");
        } else {
            m->colors[0] = color(config, m->rows == 1 ? "color" : "memcolor", "green");
            m->colors[1] = color(config, "swapcolor", "orange");
        }
        gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(m->widget), graph, m, NULL);
    } else {
        g_printerr("fbpanel4: unknown plugin %s\n", type);
        g_free(m);
        return NULL;
    }
    g_object_set_data_full(G_OBJECT(m->widget), "monitor", m, monitor_free);
    sample(m);
    m->timer = g_timeout_add(interval, sample, m);
    return m->widget;
}
