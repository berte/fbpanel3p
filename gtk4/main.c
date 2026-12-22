/* SPDX-License-Identifier: GPL-2.0-only */

#include <locale.h>
#include <signal.h>
#include <glib-unix.h>
#include <math.h>
#include "fbpanel.h"
#ifdef WAYLAND
#include <gdk/wayland/gdkwayland.h>
#include <gtk4-layer-shell.h>
#endif

#define WAYLAND_BACKGROUND_ALPHA 210

static char *profile_file;
static gboolean quit;
static gboolean configure;
static Panel *current;

gchar *panel_get_profile_file(void)
{
    return profile_file;
}

void reload_panel(Panel *p)
{
    g_main_loop_quit(p->loop);
}

static gboolean signal_panel(gpointer data)
{
    quit = GPOINTER_TO_INT(data);
    if (current)
        reload_panel(current);
    return G_SOURCE_CONTINUE;
}

static gboolean close_panel(GtkWindow *window, Panel *p)
{
    quit = TRUE;
    reload_panel(p);
    return TRUE;
}

static void background(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer data)
{
    Panel *p = data;
    int r = MIN(p->radius, MIN(w, h) / 2);
    if (r) {
        cairo_arc(cr, w-r, r, r, -G_PI_2, 0);
        cairo_arc(cr, w-r, h-r, r, 0, G_PI_2);
        cairo_arc(cr, r, h-r, r, G_PI_2, G_PI);
        cairo_arc(cr, r, r, r, G_PI, 3 * G_PI_2);
        cairo_clip(cr);
    }
    GdkRGBA color;
    GtkStyleContext *style = gtk_widget_get_style_context(GTK_WIDGET(area));
    if (!gtk_style_context_lookup_color(style, "theme_bg_color", &color))
        gdk_rgba_parse(&color, "#dedede");
    gboolean transparent = flag(p->global, "transparent", FALSE);
    if (p->wayland && transparent) {
        color.alpha = CLAMP(number(p->global, "waylandopacity", WAYLAND_BACKGROUND_ALPHA), 0, 255) / 255.;
    }
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_paint(cr);
    if (transparent && p->backend->paint) {
        cairo_save(cr);
        cairo_scale(cr, 1.0 / p->scale, 1.0 / p->scale);
        p->backend->paint(p, cr, p->x, p->y);
        cairo_restore(cr);
    }
    if (transparent) {
        if (!gdk_rgba_parse(&color, value(p->global, "tintcolor", "white")))
            gdk_rgba_parse(&color, "white");
        color.alpha = CLAMP(number(p->global, "alpha", PANEL_TINT_ALPHA), 0, 255) / 255.;
        gdk_cairo_set_source_rgba(cr, &color);
        cairo_paint(cr);
    }
}

static void context_click(GtkGestureClick *click, int count, double x, double y, Panel *p)
{
    if (gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(click)) & GDK_CONTROL_MASK) {
        gtk_gesture_set_state(GTK_GESTURE(click), GTK_EVENT_SEQUENCE_CLAIMED);
        show_settings(p);
    }
}

static gboolean scroll(GtkEventControllerScroll *ctl, double dx, double dy, Panel *p)
{
    p->backend->scroll(p, dy < 0 ? -1 : 1);
    return TRUE;
}

static void start_panel(Panel *p)
{
    xconf *g = p->global;
    const char *edge = value(g, "edge", "bottom");
    p->edge = equal(edge, "left") ? GTK_POS_LEFT : equal(edge, "right") ? GTK_POS_RIGHT :
        equal(edge, "top") ? GTK_POS_TOP : GTK_POS_BOTTOM;
    p->orientation = p->edge == GTK_POS_TOP || p->edge == GTK_POS_BOTTOM ?
        GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL;
    p->popup_side = p->edge == GTK_POS_BOTTOM ? GTK_POS_TOP : p->edge == GTK_POS_TOP ?
        GTK_POS_BOTTOM : p->edge == GTK_POS_LEFT ? GTK_POS_RIGHT : GTK_POS_LEFT;
    p->size = CLAMP(number(g, "height", PANEL_HEIGHT_DEFAULT),
        PANEL_HEIGHT_MIN, PANEL_HEIGHT_MAX);
    p->icon_size = CLAMP(number(g, "maxelemheight", p->size), PANEL_HEIGHT_MIN, p->size);
    p->radius = flag(g, "roundcorners", FALSE) ?
        CLAMP(number(g, "roundcornersradius", PANEL_CORNER_RADIUS), 0, p->size/2) : 0;
    p->dynamic = equal(value(g, "widthtype", ""), "request");
    p->autohide = flag(g, "autohide", FALSE);
    p->last_hover = g_get_monotonic_time();
    p->window = gtk_window_new();
    GtkWindow *win = GTK_WINDOW(p->window);
    gtk_window_set_title(win, "panel");
    gtk_window_set_decorated(win, FALSE);
    gtk_window_set_resizable(win, FALSE);
    gtk_widget_set_name(p->window, "fbpanel");
    g_signal_connect(win, "close-request", G_CALLBACK(close_panel), p);

    GtkWidget *overlay = gtk_overlay_new();
    gtk_window_set_child(win, overlay);
    p->background = gtk_drawing_area_new();
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(p->background), background, p, NULL);
    gtk_overlay_set_child(GTK_OVERLAY(overlay), p->background);
    p->box = gtk_box_new(p->orientation, MAX(0, number(g, "spacing", 0)));
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), p->box);
    gtk_widget_set_overflow(p->box, GTK_OVERFLOW_HIDDEN);
    gtk_widget_set_margin_start(p->box, horizontal(p) ? p->radius : 0);
    gtk_widget_set_margin_end(p->box, horizontal(p) ? p->radius : 0);
    gtk_widget_set_margin_top(p->box, horizontal(p) ? 0 : p->radius);
    gtk_widget_set_margin_bottom(p->box, horizontal(p) ? 0 : p->radius);
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_SECONDARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click), GTK_PHASE_CAPTURE);
    g_signal_connect(click, "pressed", G_CALLBACK(context_click), p);
    gtk_widget_add_controller(p->window, GTK_EVENT_CONTROLLER(click));
    GtkEventController *wheel = gtk_event_controller_scroll_new(
        GTK_EVENT_CONTROLLER_SCROLL_VERTICAL | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
    g_signal_connect(wheel, "scroll", G_CALLBACK(scroll), p);
    gtk_widget_add_controller(p->window, wheel);

    p->backend->start(p);
    for (int i = 0; ; i++) {
        xconf *plugin = xconf_find(p->profile, "plugin", i);
        if (!plugin)
            break;
        const char *type = value(plugin, "type", "");
        GtkWidget *w = make_widget(p, type, xconf_find(plugin, "config", 0));
        if (!w)
            continue;
        gtk_widget_set_name(w, type);
        gboolean expand = flag(plugin, "expand", FALSE);
        gtk_widget_set_hexpand(w, horizontal(p) && expand);
        gtk_widget_set_vexpand(w, !horizontal(p) && expand);
        int border = MAX(0, number(plugin, "border", 0));
        int padding = MAX(0, number(plugin, "padding", 0));
        gtk_widget_set_margin_start(w, border + (horizontal(p) ? padding : 0));
        gtk_widget_set_margin_end(w, border + (horizontal(p) ? padding : 0));
        gtk_widget_set_margin_top(w, border + (horizontal(p) ? 0 : padding));
        gtk_widget_set_margin_bottom(w, border + (horizontal(p) ? 0 : padding));
        gtk_box_append(GTK_BOX(p->box), w);
    }
    if (p->backend->ready)
        p->backend->ready(p);
    gtk_widget_set_visible(p->window, TRUE);
    if (configure) {
        show_settings(p);
        configure = FALSE;
    }
}

static void style_panel(void)
{
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "window#fbpanel { background: transparent; }"
        "#fbpanel button { min-width: 0; min-height: 0; margin: 0; padding: 0; border: 0; }"
        "#fbpanel button:hover { background: alpha(currentColor,0.12); }"
        "#fbpanel button.active { background: alpha(currentColor,0.22); }"
        "#fbpanel button.urgent { color: #e8590c; }"
        "#fbpanel popover button { padding: 4px 8px; }"
        "#fbpanel levelbar block { min-width: 4px; min-height: 4px; }", -1);
    gtk_style_context_add_provider_for_display(gdk_display_get_default(),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    gtk_icon_theme_add_search_path(gtk_icon_theme_get_for_display(gdk_display_get_default()),
        DATADIR "/images");
}

int main(int argc, char **argv)
{
    setlocale(LC_ALL, "");
    char *profile = NULL;
    gboolean version = FALSE;
    int level = 0;
    GOptionEntry options[] = {
        {"profile", 'p', 0, G_OPTION_ARG_STRING, &profile, "Profile name", "NAME"},
        {"configure", 'C', 0, G_OPTION_ARG_NONE, &configure, "Open settings", NULL},
        {"version", 'v', 0, G_OPTION_ARG_NONE, &version, "Show version", NULL},
        {"log", 0, 0, G_OPTION_ARG_INT, &level, "Log level", "LEVEL"},
        {NULL}
    };
    GOptionContext *context = g_option_context_new("- GTK 4 desktop panel");
    g_option_context_add_main_entries(context, options, NULL);
    GError *error = NULL;
    if (!g_option_context_parse(context, &argc, &argv, &error)) {
        g_printerr("%s\n", error->message);
        return 1;
    }
    g_option_context_free(context);
    if (version) {
        g_print("fbpanel4 %s (GTK %u.%u.%u)\n", PROJECT_VERSION, gtk_get_major_version(),
            gtk_get_minor_version(), gtk_get_micro_version());
        return 0;
    }
    if (!profile)
        profile = g_strdup("default");
    if (!*profile || strchr(profile, '/') || equal(profile, ".") || equal(profile, ".."))
        return 1;
    const PanelBackend *backend = NULL;
#if defined(WAYLAND) && defined(GTK4_X11)
    gdk_set_allowed_backends("wayland,x11");
#elif defined(WAYLAND)
    gdk_set_allowed_backends("wayland");
#else
    gdk_set_allowed_backends("x11");
#endif
    if (!gtk_init_check()) {
        g_printerr("fbpanel4 cannot open a supported display\n");
        return 1;
    }
#ifdef GTK4_X11
    if (GDK_IS_X11_DISPLAY(gdk_display_get_default()))
        backend = &x11_backend;
#endif
#ifdef WAYLAND
    if (GDK_IS_WAYLAND_DISPLAY(gdk_display_get_default())) {
        if (!gtk_layer_is_supported()) {
            g_printerr("fbpanel4 requires a Wayland compositor with layer shell.\n");
#ifdef GTK4_X11
            g_printerr("For XWayland, set GDK_BACKEND=x11.\n");
#endif
            return 1;
        }
        backend = &wayland_backend;
    }
#endif
    if (!backend)
        return 1;
    profile_file = g_build_filename(g_get_user_config_dir(), "fbpanel3", profile, NULL);
    if (!g_file_test(profile_file, G_FILE_TEST_IS_REGULAR)) {
        char *args[] = { LIBEXECDIR "/make_profile", profile, NULL };
        int status;
        if (!g_spawn_sync(NULL, args, NULL, 0, NULL, NULL, NULL, NULL, &status, &error) ||
            !g_spawn_check_wait_status(status, &error)) {
            g_printerr("%s\n", error->message);
            return 1;
        }
    }
    style_panel();
    g_unix_signal_add(SIGUSR1, signal_panel, GINT_TO_POINTER(FALSE));
    g_unix_signal_add(SIGUSR2, signal_panel, GINT_TO_POINTER(TRUE));
    g_unix_signal_add(SIGTERM, signal_panel, GINT_TO_POINTER(TRUE));
    do {
        Panel panel = {.backend = backend};
        Panel *p = current = &panel;
        p->profile = xconf_new_from_file(profile_file, profile);
        p->global = xconf_find(p->profile, "global", 0);
        if (!p->global) {
            g_printerr("Missing Global block in %s\n", profile_file);
            return 1;
        }
        p->loop = g_main_loop_new(NULL, FALSE);
        start_panel(p);
        g_main_loop_run(p->loop);
        backend->stop(p);
        if (p->settings)
            gtk_window_destroy(GTK_WINDOW(p->settings));
        gtk_window_destroy(GTK_WINDOW(p->window));
        if (backend->finish)
            backend->finish(p);
        xconf_del(p->profile, FALSE);
        g_main_loop_unref(p->loop);
        current = NULL;
    } while (!quit);
    g_free(profile_file);
    g_free(profile);
    return 0;
}
