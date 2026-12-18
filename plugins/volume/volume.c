#include "volume.h"
#include <pulse/glib-mainloop.h>
#include <pulse/pulseaudio.h>

#define VOLUME_LOW_MAX 33
#define VOLUME_MEDIUM_MAX 66
#define VOLUME_MAX_PERCENT 100
#define VOLUME_STEP 2
#define SLIDER_WIDTH_PX 48
#define SLIDER_HEIGHT_PX 150
#define RETRY_SECONDS 3

typedef struct {
    pa_glib_mainloop *loop;
    pa_context *context;
    pa_cvolume channels;
    guint32 index;
    int level;
    gboolean muted;
    guint retry;
    GtkWidget *button, *image, *scale;
#if GTK_MAJOR_VERSION == 3
    GtkWidget *popup;
    GtkPositionType side;
#endif
} Volume;

static void connect_audio(Volume *v);
static void change_level(GtkRange *scale, Volume *v);

static void
update(Volume *v)
{
    gboolean ready = v->index != PA_INVALID_INDEX;
    const char *icon;

    if (!ready || v->muted || !v->level)
        icon = "audio-volume-muted-symbolic";
    else if (v->level <= VOLUME_LOW_MAX)
        icon = "audio-volume-low-symbolic";
    else if (v->level <= VOLUME_MEDIUM_MAX)
        icon = "audio-volume-medium-symbolic";
    else
        icon = "audio-volume-high-symbolic";

#if GTK_MAJOR_VERSION >= 4
    gtk_image_set_from_icon_name(GTK_IMAGE(v->image), icon);
#else
    gtk_image_set_from_icon_name(GTK_IMAGE(v->image), icon, GTK_ICON_SIZE_MENU);
#endif
    if (ready) {
        g_autofree char *text = g_strdup_printf("Volume %d%%%s", v->level,
                                               v->muted ? " (muted)" : "");
        gtk_widget_set_tooltip_text(v->button, text);
    } else {
        gtk_widget_set_tooltip_text(v->button, "No audio output");
    }

    gtk_widget_set_sensitive(v->scale, ready);
    g_signal_handlers_block_by_func(v->scale, change_level, v);
    gtk_range_set_value(GTK_RANGE(v->scale), v->level);
    g_signal_handlers_unblock_by_func(v->scale, change_level, v);
}

static void
release(pa_operation *operation)
{
    if (operation)
        pa_operation_unref(operation);
}

static void
sink_info(pa_context *context, const pa_sink_info *sink, int end, void *data)
{
    Volume *v = data;
    if (end > 0)
        return;
    if (!sink) {
        v->index = PA_INVALID_INDEX;
    } else {
        v->index = sink->index;
        v->channels = sink->volume;
        guint64 peak = pa_cvolume_max(&v->channels);
        v->level = (peak * VOLUME_MAX_PERCENT + PA_VOLUME_NORM / 2) / PA_VOLUME_NORM;
        v->muted = sink->mute;
    }
    update(v);
}

static void
refresh(Volume *v)
{
    release(pa_context_get_sink_info_by_name(v->context, NULL, sink_info, v));
}

static void
changed(pa_context *context, pa_subscription_event_type_t event, uint32_t index, void *data)
{
    Volume *v = data;
    if ((event & PA_SUBSCRIPTION_EVENT_FACILITY_MASK) == PA_SUBSCRIPTION_EVENT_SERVER ||
        v->index == PA_INVALID_INDEX || v->index == index)
        refresh(v);
}

static void
disconnect_audio(Volume *v)
{
    if (!v->context)
        return;
    pa_context_set_state_callback(v->context, NULL, NULL);
    pa_context_set_subscribe_callback(v->context, NULL, NULL);
    pa_context_disconnect(v->context);
    pa_context_unref(v->context);
    v->context = NULL;
}

static gboolean
retry_audio(gpointer data)
{
    Volume *v = data;
    v->retry = 0;
    disconnect_audio(v);
    connect_audio(v);
    return G_SOURCE_REMOVE;
}

static void
disconnected(Volume *v)
{
    v->index = PA_INVALID_INDEX;
    update(v);
    if (!v->retry)
        v->retry = g_timeout_add_seconds(RETRY_SECONDS, retry_audio, v);
}

static void
state_changed(pa_context *context, void *data)
{
    Volume *v = data;
    switch (pa_context_get_state(context)) {
    case PA_CONTEXT_READY:
        pa_context_set_subscribe_callback(context, changed, v);
        release(pa_context_subscribe(context, PA_SUBSCRIPTION_MASK_SERVER |
            PA_SUBSCRIPTION_MASK_SINK, NULL, NULL));
        refresh(v);
        break;
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED:
        disconnected(v);
        break;
    default:
        break;
    }
}

static void
connect_audio(Volume *v)
{
    v->context = pa_context_new(pa_glib_mainloop_get_api(v->loop), "fbpanel");
    if (v->context) {
        pa_context_set_state_callback(v->context, state_changed, v);
        if (pa_context_connect(v->context, NULL, PA_CONTEXT_NOAUTOSPAWN, NULL) >= 0)
            return;
    }
    disconnected(v);
}

static void
volume_free(gpointer data)
{
    Volume *v = data;
    if (v->retry)
        g_source_remove(v->retry);
    disconnect_audio(v);
#if GTK_MAJOR_VERSION == 3
    gtk_widget_destroy(v->popup);
#endif
    pa_glib_mainloop_free(v->loop);
    g_free(v);
}

static void
set_level(Volume *v, int level)
{
    if (v->index == PA_INVALID_INDEX)
        return;
    v->level = CLAMP(level, 0, VOLUME_MAX_PERCENT);
    pa_volume_t target = (v->level * PA_VOLUME_NORM + VOLUME_MAX_PERCENT / 2)
        / VOLUME_MAX_PERCENT;
    pa_cvolume_scale(&v->channels, target);
    release(pa_context_set_sink_volume_by_index(v->context, v->index, &v->channels, NULL, NULL));
    update(v);
}

static void
change_level(GtkRange *scale, Volume *v)
{
    set_level(v, (int)(gtk_range_get_value(scale) + 0.5));
}

static void
toggle_mute(Volume *v)
{
    if (v->index == PA_INVALID_INDEX)
        return;
    v->muted = !v->muted;
    release(pa_context_set_sink_mute_by_index(v->context, v->index, v->muted, NULL, NULL));
    update(v);
}

#if GTK_MAJOR_VERSION >= 4
static gboolean
scrolled(GtkEventControllerScroll *controller, double dx, double dy, Volume *v)
{
    set_level(v, v->level + (dy < 0 ? VOLUME_STEP : -VOLUME_STEP));
    return TRUE;
}
#else
static gboolean
hide_slider(GtkWidget *window, GdkEvent *event, gpointer data)
{
    gtk_widget_hide(window);
    return FALSE;
}

static void
show_slider(GtkWidget *button, Volume *v)
{
    if (gtk_widget_get_visible(v->popup)) {
        gtk_widget_hide(v->popup);
        return;
    }
    GtkWidget *top = gtk_widget_get_toplevel(button);
    gint x, y, dx, dy;
    int w = gtk_widget_get_allocated_width(button);
    int h = gtk_widget_get_allocated_height(button);
    GtkRequisition req;
    gtk_widget_get_preferred_size(v->popup, NULL, &req);
    gdk_window_get_origin(gtk_widget_get_window(top), &x, &y);
    gtk_widget_translate_coordinates(button, top, 0, 0, &dx, &dy);
    x += dx;
    y += dy;
    GdkRectangle bounds;
    gdk_monitor_get_geometry(gdk_display_get_monitor_at_point(
        gtk_widget_get_display(top), x, y), &bounds);
    x += v->side == GTK_POS_LEFT ? -req.width :
        v->side == GTK_POS_RIGHT ? w : (w - req.width) / 2;
    y += v->side == GTK_POS_TOP ? -req.height :
        v->side == GTK_POS_BOTTOM ? h : (h - req.height) / 2;
    gtk_window_move(GTK_WINDOW(v->popup),
        CLAMP(x, bounds.x, bounds.x + bounds.width - req.width),
        CLAMP(y, bounds.y, bounds.y + bounds.height - req.height));
    gtk_window_present(GTK_WINDOW(v->popup));
}

static gboolean
scrolled(GtkWidget *widget, GdkEventScroll *event, Volume *v)
{
    gboolean up = event->direction == GDK_SCROLL_UP || event->direction == GDK_SCROLL_LEFT ||
        (event->direction == GDK_SCROLL_SMOOTH && event->delta_y < 0);
    set_level(v, v->level + (up ? VOLUME_STEP : -VOLUME_STEP));
    return TRUE;
}

static gboolean
pressed(GtkWidget *widget, GdkEventButton *event, Volume *v)
{
    if (event->type != GDK_BUTTON_PRESS || event->button != GDK_BUTTON_MIDDLE)
        return FALSE;
    toggle_mute(v);
    return TRUE;
}
#endif

GtkWidget *
volume_new(int size, GtkPositionType side)
{
    Volume *v = g_new0(Volume, 1);
    v->index = PA_INVALID_INDEX;
    v->loop = pa_glib_mainloop_new(NULL);
    v->image = gtk_image_new();
    v->scale = gtk_scale_new_with_range(GTK_ORIENTATION_VERTICAL, 0, VOLUME_MAX_PERCENT, 1);
    gtk_widget_set_size_request(v->scale, SLIDER_WIDTH_PX, SLIDER_HEIGHT_PX);
    gtk_scale_set_draw_value(GTK_SCALE(v->scale), TRUE);
    gtk_scale_set_digits(GTK_SCALE(v->scale), 0);
    gtk_range_set_inverted(GTK_RANGE(v->scale), TRUE);
    g_signal_connect(v->scale, "value-changed", G_CALLBACK(change_level), v);
#if GTK_MAJOR_VERSION >= 4
    v->button = gtk_menu_button_new();
    GtkWidget *popover = gtk_popover_new();
    gtk_menu_button_set_child(GTK_MENU_BUTTON(v->button), v->image);
    gtk_menu_button_set_has_frame(GTK_MENU_BUTTON(v->button), FALSE);
    gtk_popover_set_child(GTK_POPOVER(popover), v->scale);
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_MIDDLE);
    g_signal_connect_swapped(click, "pressed", G_CALLBACK(toggle_mute), v);
    gtk_widget_add_controller(v->button, GTK_EVENT_CONTROLLER(click));
    GtkEventController *scroll = gtk_event_controller_scroll_new(
        GTK_EVENT_CONTROLLER_SCROLL_VERTICAL | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE);
    g_signal_connect(scroll, "scroll", G_CALLBACK(scrolled), v);
    gtk_widget_add_controller(v->button, scroll);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(v->button), popover);
    gtk_popover_set_position(GTK_POPOVER(popover), side);
#else
    v->side = side;
    v->button = gtk_button_new();
    v->popup = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_decorated(GTK_WINDOW(v->popup), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(v->popup), FALSE);
    gtk_window_set_skip_taskbar_hint(GTK_WINDOW(v->popup), TRUE);
    gtk_window_set_skip_pager_hint(GTK_WINDOW(v->popup), TRUE);
    gtk_window_set_type_hint(GTK_WINDOW(v->popup), GDK_WINDOW_TYPE_HINT_UTILITY);
    g_signal_connect(v->popup, "focus-out-event", G_CALLBACK(hide_slider), NULL);
    g_signal_connect(v->popup, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), NULL);
    g_signal_connect(v->button, "clicked", G_CALLBACK(show_slider), v);
    gtk_container_add(GTK_CONTAINER(v->button), v->image);
    gtk_container_add(GTK_CONTAINER(v->popup), v->scale);
    gtk_widget_show(v->scale);
    gtk_button_set_relief(GTK_BUTTON(v->button), GTK_RELIEF_NONE);
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_data(css,
        "button { padding: 0; border: 0; min-height: 0; min-width: 0; }", -1, NULL);
    gtk_style_context_add_provider(gtk_widget_get_style_context(v->button),
        GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
    gtk_widget_add_events(v->button, GDK_SCROLL_MASK);
    g_signal_connect(v->button, "scroll-event", G_CALLBACK(scrolled), v);
    g_signal_connect(v->button, "button-press-event", G_CALLBACK(pressed), v);
    gtk_widget_show_all(v->button);
#endif
    gtk_image_set_pixel_size(GTK_IMAGE(v->image), size);
    g_object_set_data_full(G_OBJECT(v->button), "volume", v, volume_free);
    update(v);
    connect_audio(v);
    return v->button;
}

#if GTK_MAJOR_VERSION == 3
#include "plugin.h"

static int
volume_constructor(plugin_instance *p)
{
    GtkPositionType side = p->panel->edge == EDGE_BOTTOM ? GTK_POS_TOP :
        p->panel->edge == EDGE_LEFT ? GTK_POS_RIGHT :
        p->panel->edge == EDGE_RIGHT ? GTK_POS_LEFT : GTK_POS_BOTTOM;
    GtkWidget *button = volume_new(p->panel->max_elem_height, side);
    gtk_container_add(GTK_CONTAINER(p->pwid), button);
    return 1;
}

static void
volume_destructor(plugin_instance *p)
{
    GtkWidget *button = gtk_bin_get_child(GTK_BIN(p->pwid));
    g_object_set_data(G_OBJECT(button), "volume", NULL);
}

static plugin_class class = {
    .type = "volume",
    .name = "Volume",
    .version = "3.0",
    .description = "PulseAudio and PipeWire volume control",
    .priv_size = sizeof(plugin_instance),
    .constructor = volume_constructor,
    .destructor = volume_destructor,
};
static plugin_class *class_ptr = &class;
#endif
