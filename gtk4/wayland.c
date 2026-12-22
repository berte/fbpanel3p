/* SPDX-License-Identifier: GPL-2.0-only */

#include "fbpanel.h"
#include <gtk4-layer-shell.h>
#include <gdk/wayland/gdkwayland.h>
#include <wayland-client.h>
#include "toplevel-protocol.h"
#include "workspace-protocol.h"

#define TOPLEVEL_VERSION 3
#define WORKSPACE_VERSION 1

typedef struct Wayland {
    Panel *panel;
    struct wl_registry *registry;
    struct zwlr_foreign_toplevel_manager_v1 *tasks;
    struct ext_workspace_manager_v1 *spaces;
    GList *windows, *workspaces, *groups;
    GtkWidget *taskbar, *pager, *number;
    xconf *task_config;
    gboolean use_names;
    GtkLayerShellEdge edge;
    int margin;
    guint hide_timer;
    GtkEventController *motion;
    GdkMonitor *monitor;
} Wayland;

typedef struct {
    Wayland *wl;
    struct zwlr_foreign_toplevel_handle_v1 *handle;
    GtkWidget *button, *image, *label;
    gboolean active, minimized, maximized;
    GtkWidget *menu;
} Task;

typedef struct {
    Wayland *wl;
    struct ext_workspace_handle_v1 *handle;
    GtkWidget *button;
    char *name;
    gboolean active, can_activate;
} Workspace;

static void set_hidden(Wayland *wl, gboolean hidden)
{
    Panel *p = wl->panel;
    int keep = CLAMP(number(p->global, "heightwhenhidden", PANEL_HIDDEN_HEIGHT), 1, p->size);
    gtk_layer_set_margin(GTK_WINDOW(p->window), wl->edge, hidden ? keep - p->size : wl->margin);
    p->hidden = hidden;
}

static gboolean hide_panel(gpointer data)
{
    Wayland *wl = data;
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(wl->panel->window));
    if (wl->panel->settings || (focus && gtk_widget_get_ancestor(focus, GTK_TYPE_POPOVER)))
        return G_SOURCE_CONTINUE;
    wl->hide_timer = 0;
    set_hidden(wl, TRUE);
    return G_SOURCE_REMOVE;
}

static void leave(GtkEventControllerMotion *motion, Wayland *wl)
{
    if (!wl->hide_timer)
        wl->hide_timer = g_timeout_add_seconds(AUTOHIDE_DELAY_SEC, hide_panel, wl);
}

static void enter(GtkEventControllerMotion *motion, double x, double y, Wayland *wl)
{
    g_clear_handle_id(&wl->hide_timer, g_source_remove);
    set_hidden(wl, FALSE);
}

static void resize_panel(GdkMonitor *monitor, GParamSpec *pspec, Wayland *wl)
{
    Panel *p = wl->panel;
    GdkRectangle geometry;
    gdk_monitor_get_geometry(monitor, &geometry);
    int full = horizontal(p) ? geometry.width : geometry.height;
    int length = number(p->global, "width", 100);
    if (!equal(value(p->global, "widthtype", "percent"), "pixel"))
        length = full * CLAMP(length, 1, 100) / 100;
    length = p->dynamic ? -1 : CLAMP(length, 1, full);
    gtk_widget_set_size_request(p->background, horizontal(p) ? length : p->size,
        horizontal(p) ? p->size : length);
}

static void setup_layer(Wayland *wl)
{
    Panel *p = wl->panel;
    GtkWindow *win = GTK_WINDOW(p->window);
    xconf *g = p->global;
    gtk_layer_init_for_window(win);
    gtk_layer_set_namespace(win, "fbpanel");
    gtk_layer_set_layer(win, equal(value(g, "layer", ""), "below") ?
        GTK_LAYER_SHELL_LAYER_BOTTOM : GTK_LAYER_SHELL_LAYER_TOP);
    gtk_layer_set_keyboard_mode(win, GTK_LAYER_SHELL_KEYBOARD_MODE_NONE);
    wl->edge = p->edge == GTK_POS_LEFT ? GTK_LAYER_SHELL_EDGE_LEFT :
        p->edge == GTK_POS_RIGHT ? GTK_LAYER_SHELL_EDGE_RIGHT :
        p->edge == GTK_POS_TOP ? GTK_LAYER_SHELL_EDGE_TOP : GTK_LAYER_SHELL_EDGE_BOTTOM;
    gtk_layer_set_anchor(win, wl->edge, TRUE);
    wl->margin = MAX(0, number(g, "ymargin", 0));
    gtk_layer_set_margin(win, wl->edge, wl->margin);
    const char *align = value(g, "allign", value(g, "align", "center"));
    if (equal(align, "left") || equal(align, "right")) {
        gboolean start = equal(align, "left");
        GtkLayerShellEdge side = horizontal(p) ?
            (start ? GTK_LAYER_SHELL_EDGE_LEFT : GTK_LAYER_SHELL_EDGE_RIGHT) :
            (start ? GTK_LAYER_SHELL_EDGE_TOP : GTK_LAYER_SHELL_EDGE_BOTTOM);
        gtk_layer_set_anchor(win, side, TRUE);
        gtk_layer_set_margin(win, side, MAX(0, number(g, "xmargin", number(g, "margin", 0))));
    }
    gtk_layer_set_exclusive_zone(win, !p->autohide && flag(g, "setpartialstrut", TRUE) ?
        p->size + wl->margin : 0);
    if (p->autohide) {
        GtkEventController *motion = wl->motion = gtk_event_controller_motion_new();
        g_signal_connect(motion, "enter", G_CALLBACK(enter), wl);
        g_signal_connect(motion, "leave", G_CALLBACK(leave), wl);
        gtk_widget_add_controller(p->window, motion);
        leave(NULL, wl);
    }
    if (p->dynamic)
        gtk_overlay_set_measure_overlay(GTK_OVERLAY(gtk_window_get_child(win)), p->box, TRUE);
    GListModel *monitors = gdk_display_get_monitors(gdk_display_get_default());
    guint index = MAX(0, number(g, "monitor", 0));
    GdkMonitor *m = g_list_model_get_item(monitors, index < g_list_model_get_n_items(monitors) ? index : 0);
    if (m) {
        gtk_layer_set_monitor(win, m);
        resize_panel(m, NULL, wl);
        g_signal_connect(m, "notify::geometry", G_CALLBACK(resize_panel), wl);
        wl->monitor = m;
    }
}

typedef struct zwlr_foreign_toplevel_handle_v1 Handle;

static void activate(Task *t)
{
    GdkSeat *seat = gdk_display_get_default_seat(gdk_display_get_default());
    if (seat)
        zwlr_foreign_toplevel_handle_v1_activate(t->handle, gdk_wayland_seat_get_wl_seat(seat));
}

static void task_action(GtkButton *button, Task *t)
{
    const char *action = gtk_widget_get_name(GTK_WIDGET(button));
    gtk_popover_popdown(GTK_POPOVER(t->menu));
    if (equal(action, "Activate"))
        activate(t);
    else if (equal(action, "Minimize"))
        zwlr_foreign_toplevel_handle_v1_set_minimized(t->handle);
    else if (equal(action, "Maximize"))
        zwlr_foreign_toplevel_handle_v1_set_maximized(t->handle);
    else if (equal(action, "Restore"))
        zwlr_foreign_toplevel_handle_v1_unset_maximized(t->handle);
    else if (equal(action, "Close"))
        zwlr_foreign_toplevel_handle_v1_close(t->handle);
}

static void task_menu(Task *t)
{
    if (t->menu)
        gtk_widget_unparent(t->menu);
    t->menu = gtk_popover_new();
    gtk_widget_set_parent(t->menu, t->button);
    gtk_popover_set_position(GTK_POPOVER(t->menu), t->wl->panel->popup_side);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_popover_set_child(GTK_POPOVER(t->menu), box);
    const char *names[] = {"Activate", "Minimize", t->maximized ? "Restore" : "Maximize", "Close"};
    for (guint i = 0; i < G_N_ELEMENTS(names); i++) {
        GtkWidget *button = gtk_button_new_with_label(names[i]);
        gtk_widget_set_name(button, names[i]);
        g_signal_connect(button, "clicked", G_CALLBACK(task_action), t);
        gtk_box_append(GTK_BOX(box), button);
    }
    gtk_popover_popup(GTK_POPOVER(t->menu));
}

static void task_click(GtkGestureClick *gesture, int n, double x, double y, Task *t)
{
    switch (gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture))) {
    case GDK_BUTTON_PRIMARY:
        if (t->active)
            zwlr_foreign_toplevel_handle_v1_set_minimized(t->handle);
        else
            activate(t);
        break;
    case GDK_BUTTON_MIDDLE:
        zwlr_foreign_toplevel_handle_v1_close(t->handle);
        break;
    case GDK_BUTTON_SECONDARY:
        task_menu(t);
        break;
    }
}

static void task_title(void *data, Handle *handle, const char *title)
{
    Task *t = data;
    if (t->label)
        gtk_label_set_text(GTK_LABEL(t->label), title);
    if (flag(t->wl->task_config, "tooltips", TRUE))
        gtk_widget_set_tooltip_text(t->button, title);
}

static void task_app(void *data, Handle *handle, const char *app)
{
    Task *t = data;
    GtkIconTheme *theme = gtk_icon_theme_get_for_display(gdk_display_get_default());
    g_autofree char *lower = g_ascii_strdown(app, -1);
    const char *icon = gtk_icon_theme_has_icon(theme, app) ? app :
        gtk_icon_theme_has_icon(theme, lower) ? lower : "application-x-executable";
    gtk_image_set_from_icon_name(GTK_IMAGE(t->image), icon);
}

static void task_output(void *data, Handle *handle, struct wl_output *output) {}
static void task_parent(void *data, Handle *handle, Handle *parent) {}
static void task_done(void *data, Handle *handle) {}

static void task_state(void *data, Handle *handle, struct wl_array *states)
{
    Task *t = data;
    uint32_t *state;
    t->active = t->minimized = t->maximized = FALSE;
    wl_array_for_each(state, states) {
        if (*state == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED)
            t->active = TRUE;
        if (*state == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED)
            t->maximized = TRUE;
        if (*state == ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED)
            t->minimized = TRUE;
    }
    if (t->active)
        gtk_widget_add_css_class(t->button, "active");
    else
        gtk_widget_remove_css_class(t->button, "active");
    gtk_widget_set_visible(t->button, flag(t->wl->task_config,
        t->minimized ? "showiconified" : "showmapped", TRUE));
}

static void task_closed(void *data, Handle *handle)
{
    Task *t = data;
    if (t->menu)
        gtk_widget_unparent(t->menu);
    t->wl->windows = g_list_remove(t->wl->windows, t);
    if (t->wl->taskbar)
        gtk_box_remove(GTK_BOX(t->wl->taskbar), t->button);
    else
        g_object_unref(t->button);
    zwlr_foreign_toplevel_handle_v1_destroy(handle);
    g_free(t);
}

static const struct zwlr_foreign_toplevel_handle_v1_listener task_events = {
    task_title, task_app, task_output, task_output, task_state, task_done, task_closed, task_parent
};

typedef struct zwlr_foreign_toplevel_manager_v1 TaskManager;

static void new_task(void *data, TaskManager *manager, Handle *handle)
{
    Wayland *wl = data;
    Panel *p = wl->panel;
    Task *t = g_new0(Task, 1);
    t->wl = wl;
    t->handle = handle;
    t->button = gtk_button_new();
    gtk_button_set_has_frame(GTK_BUTTON(t->button), FALSE);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, TASK_ICON_GAP_PX);
    t->image = gtk_image_new_from_icon_name("application-x-executable");
    gtk_image_set_pixel_size(GTK_IMAGE(t->image), p->icon_size);
    gtk_box_append(GTK_BOX(box), t->image);
    if (horizontal(p) && !flag(wl->task_config, "iconsonly", FALSE)) {
        t->label = gtk_label_new("");
        gtk_label_set_ellipsize(GTK_LABEL(t->label), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(t->label), task_label_chars(wl->task_config));
        gtk_box_append(GTK_BOX(box), t->label);
    }
    gtk_button_set_child(GTK_BUTTON(t->button), box);
    GtkGesture *click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 0);
    g_signal_connect(click, "pressed", G_CALLBACK(task_click), t);
    gtk_widget_add_controller(t->button, GTK_EVENT_CONTROLLER(click));
    if (wl->taskbar)
        gtk_box_append(GTK_BOX(wl->taskbar), t->button);
    else
        g_object_ref_sink(t->button);
    wl->windows = g_list_append(wl->windows, t);
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &task_events, t);
}

static void tasks_finished(void *data, TaskManager *manager)
{
    ((Wayland *)data)->tasks = NULL;
    zwlr_foreign_toplevel_manager_v1_destroy(manager);
}

static const struct zwlr_foreign_toplevel_manager_v1_listener task_manager_events = {
    new_task, tasks_finished
};

typedef struct ext_workspace_manager_v1 SpaceManager;
typedef struct ext_workspace_handle_v1 Space;
typedef struct ext_workspace_group_handle_v1 Group;

static void switch_space(Workspace *ws)
{
    if (ws->can_activate && ws->wl->spaces) {
        ext_workspace_handle_v1_activate(ws->handle);
        ext_workspace_manager_v1_commit(ws->wl->spaces);
    }
}

static void wayland_scroll(Panel *p, int delta)
{
    Wayland *wl = p->wayland;
    for (GList *l = wl->workspaces; l; l = l->next) {
        Workspace *ws = l->data;
        if (!ws->active)
            continue;
        GList *next = delta > 0 ? l->next : l->prev;
        if (!next)
            next = delta > 0 ? wl->workspaces : g_list_last(wl->workspaces);
        switch_space(next->data);
        break;
    }
}

static void space_name(void *data, Space *handle, const char *name)
{
    Workspace *ws = data;
    g_free(ws->name);
    ws->name = g_strdup(name);
}

static void space_state(void *data, Space *handle, uint32_t state)
{
    Workspace *ws = data;
    ws->active = state & EXT_WORKSPACE_HANDLE_V1_STATE_ACTIVE;
    if (!ws->button)
        return;
    if (ws->active)
        gtk_widget_add_css_class(ws->button, "active");
    else
        gtk_widget_remove_css_class(ws->button, "active");
    gtk_widget_set_visible(ws->button, !(state & EXT_WORKSPACE_HANDLE_V1_STATE_HIDDEN));
}

static void space_caps(void *data, Space *handle, uint32_t caps)
{
    Workspace *ws = data;
    ws->can_activate = caps & EXT_WORKSPACE_HANDLE_V1_WORKSPACE_CAPABILITIES_ACTIVATE;
}

static void space_removed(void *data, Space *handle)
{
    Workspace *ws = data;
    ws->wl->workspaces = g_list_remove(ws->wl->workspaces, ws);
    if (ws->button)
        gtk_box_remove(GTK_BOX(ws->wl->pager), ws->button);
    ext_workspace_handle_v1_destroy(handle);
    g_free(ws->name);
    g_free(ws);
}

static void space_id(void *data, Space *handle, const char *id) {}
static void space_coords(void *data, Space *handle, struct wl_array *coords) {}

static const struct ext_workspace_handle_v1_listener space_events = {
    space_id, space_name, space_coords, space_state, space_caps, space_removed
};

static void new_space(void *data, SpaceManager *manager, Space *handle)
{
    Wayland *wl = data;
    Workspace *ws = g_new0(Workspace, 1);
    ws->wl = wl;
    ws->handle = handle;
    if (wl->pager) {
        ws->button = gtk_button_new();
        gtk_button_set_has_frame(GTK_BUTTON(ws->button), FALSE);
        request_length(wl->panel, ws->button, wl->panel->size);
        g_signal_connect_swapped(ws->button, "clicked", G_CALLBACK(switch_space), ws);
        gtk_box_append(GTK_BOX(wl->pager), ws->button);
    }
    wl->workspaces = g_list_append(wl->workspaces, ws);
    ext_workspace_handle_v1_add_listener(handle, &space_events, ws);
}

static void spaces_done(void *data, SpaceManager *manager)
{
    Wayland *wl = data;
    int i = 0;
    for (GList *l = wl->workspaces; l; l = l->next) {
        Workspace *ws = l->data;
        g_autofree char *num = g_strdup_printf("%d", ++i);
        const char *title = ws->name ? ws->name : num;
        if (ws->button)
            gtk_button_set_label(GTK_BUTTON(ws->button), title);
        if (ws->active && wl->number)
            gtk_button_set_label(GTK_BUTTON(wl->number), wl->use_names ? title : num);
    }
}

static void group_removed(void *data, Group *group)
{
    Wayland *wl = data;
    wl->groups = g_list_remove(wl->groups, group);
    ext_workspace_group_handle_v1_destroy(group);
}

static void group_caps(void *data, Group *group, uint32_t caps) {}
static void group_output(void *data, Group *group, struct wl_output *output) {}
static void group_space(void *data, Group *group, Space *handle) {}

static const struct ext_workspace_group_handle_v1_listener group_events = {
    group_caps, group_output, group_output, group_space, group_space, group_removed
};

static void new_group(void *data, SpaceManager *manager, Group *group)
{
    Wayland *wl = data;
    wl->groups = g_list_prepend(wl->groups, group);
    ext_workspace_group_handle_v1_add_listener(group, &group_events, wl);
}

static void spaces_finished(void *data, SpaceManager *manager)
{
    ((Wayland *)data)->spaces = NULL;
    ext_workspace_manager_v1_destroy(manager);
}

static const struct ext_workspace_manager_v1_listener space_manager_events = {
    new_group, new_space, spaces_done, spaces_finished
};

static void global(void *data, struct wl_registry *registry, uint32_t name,
    const char *interface, uint32_t version)
{
    Wayland *wl = data;
    if (equal(interface, zwlr_foreign_toplevel_manager_v1_interface.name)) {
        wl->tasks = wl_registry_bind(registry, name, &zwlr_foreign_toplevel_manager_v1_interface,
            MIN(version, TOPLEVEL_VERSION));
        zwlr_foreign_toplevel_manager_v1_add_listener(wl->tasks, &task_manager_events, wl);
    } else if (equal(interface, ext_workspace_manager_v1_interface.name)) {
        wl->spaces = wl_registry_bind(registry, name, &ext_workspace_manager_v1_interface, WORKSPACE_VERSION);
        ext_workspace_manager_v1_add_listener(wl->spaces, &space_manager_events, wl);
    }
}

static void removed(void *data, struct wl_registry *registry, uint32_t name) {}
static const struct wl_registry_listener registry_events = {global, removed};

static void next_space(GtkButton *button, Wayland *wl)
{
    wayland_scroll(wl->panel, 1);
}

static void show_desktop(GtkButton *button, Wayland *wl)
{
    gboolean restore = TRUE;
    for (GList *l = wl->windows; l; l = l->next)
        if (!((Task *)l->data)->minimized)
            restore = FALSE;
    for (GList *l = wl->windows; l; l = l->next) {
        Task *t = l->data;
        if (restore)
            zwlr_foreign_toplevel_handle_v1_unset_minimized(t->handle);
        else
            zwlr_foreign_toplevel_handle_v1_set_minimized(t->handle);
    }
}

static GtkWidget *wayland_desktop(Panel *p, const char *type, xconf *config)
{
    Wayland *wl = p->wayland;
    if (equal(type, "taskbar") && !wl->taskbar) {
        wl->task_config = config;
        wl->taskbar = gtk_box_new(p->orientation, TASK_GAP_PX);
        gtk_widget_set_overflow(wl->taskbar, GTK_OVERFLOW_HIDDEN);
        return wl->taskbar;
    }
    if (equal(type, "wincmd") && wl->tasks) {
        GtkWidget *w = gtk_button_new();
        gtk_button_set_child(GTK_BUTTON(w), panel_image(config, "user-desktop", p->icon_size));
        gtk_widget_set_tooltip_text(w, "Minimize or restore windows");
        g_signal_connect(w, "clicked", G_CALLBACK(show_desktop), wl);
        return w;
    }
    if (equal(type, "pager") && !wl->pager && wl->spaces) {
        wl->pager = gtk_box_new(p->orientation, 1);
        return wl->pager;
    }
    if ((equal(type, "deskno") || equal(type, "deskno2")) && wl->spaces && !wl->number) {
        wl->use_names = equal(type, "deskno2");
        wl->number = gtk_button_new();
        g_signal_connect(wl->number, "clicked", G_CALLBACK(next_space), wl);
        return wl->number;
    }
    return NULL;
}

static void wayland_start(Panel *p)
{
    Wayland *wl = p->wayland = g_new0(Wayland, 1);
    wl->panel = p;
    setup_layer(wl);
    struct wl_display *display = gdk_wayland_display_get_wl_display(gdk_display_get_default());
    wl->registry = wl_display_get_registry(display);
    wl_registry_add_listener(wl->registry, &registry_events, wl);
    wl_display_roundtrip(display);
}

static void wayland_stop(Panel *p)
{
    Wayland *wl = p->wayland;
    g_clear_handle_id(&wl->hide_timer, g_source_remove);
    if (wl->motion)
        gtk_widget_remove_controller(p->window, wl->motion);
    if (wl->monitor) {
        g_signal_handlers_disconnect_by_data(wl->monitor, wl);
        g_object_unref(wl->monitor);
    }
    while (wl->windows) {
        Task *t = wl->windows->data;
        task_closed(t, t->handle);
    }
    while (wl->workspaces) {
        Workspace *ws = wl->workspaces->data;
        space_removed(ws, ws->handle);
    }
    while (wl->groups)
        group_removed(wl, wl->groups->data);
    if (wl->tasks) {
        zwlr_foreign_toplevel_manager_v1_stop(wl->tasks);
        zwlr_foreign_toplevel_manager_v1_destroy(wl->tasks);
    }
    if (wl->spaces) {
        ext_workspace_manager_v1_stop(wl->spaces);
        ext_workspace_manager_v1_destroy(wl->spaces);
    }
    wl_registry_destroy(wl->registry);
    g_free(wl);
    p->wayland = NULL;
}

const PanelBackend wayland_backend = {
    .start = wayland_start,
    .stop = wayland_stop,
    .scroll = wayland_scroll,
    .desktop = wayland_desktop,
    .tray = notifier_new
};
