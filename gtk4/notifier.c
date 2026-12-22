/* SPDX-License-Identifier: GPL-2.0-only */

#include <unistd.h>
#include "fbpanel.h"

#define DBUS_TIMEOUT_MS 3000
#define MAX_ICON_PX 2048

#define WATCHER "org.kde.StatusNotifierWatcher"
#define WATCHER_PATH "/StatusNotifierWatcher"
#define ITEM "org.kde.StatusNotifierItem"
#define DBUS_MENU "com.canonical.dbusmenu"
#define MENU_DEPTH 8

typedef struct {
    GtkWidget *box;
    GDBusConnection *bus;
    GHashTable *items;
    guint owner, host, watch, registration, signals;
    char *host_name;
    int size;
    GtkPositionType side;
    gboolean primary;
} Tray;

typedef struct {
    Tray *tray;
    char *id, *service, *path;
    GtkWidget *button, *image, *menu;
    char *menu_path;
    gboolean menu_only;
    guint watch, signals;
} Icon;

static const char watcher_xml[] =
    "<node><interface name='" WATCHER "'>"
    "<method name='RegisterStatusNotifierItem'><arg type='s' direction='in'/></method>"
    "<method name='RegisterStatusNotifierHost'><arg type='s' direction='in'/></method>"
    "<property name='RegisteredStatusNotifierItems' type='as' access='read'/>"
    "<property name='IsStatusNotifierHostRegistered' type='b' access='read'/>"
    "<property name='ProtocolVersion' type='i' access='read'/>"
    "<signal name='StatusNotifierItemRegistered'><arg type='s'/></signal>"
    "<signal name='StatusNotifierItemUnregistered'><arg type='s'/></signal>"
    "<signal name='StatusNotifierHostRegistered'/>"
    "</interface></node>";

static GWeakRef *weak_widget(GtkWidget *widget)
{
    GWeakRef *ref = g_new(GWeakRef, 1);
    g_weak_ref_init(ref, widget);
    return ref;
}

static GtkWidget *take_widget(GWeakRef *ref)
{
    GtkWidget *widget = g_weak_ref_get(ref);
    g_weak_ref_clear(ref);
    g_free(ref);
    return widget;
}

static void icon_pixmap(Icon *icon, GVariant *list)
{
    int distance = G_MAXINT;
    GVariantIter iter;
    GVariant *pixels;
    int w, h;
    g_variant_iter_init(&iter, list);
    while (g_variant_iter_loop(&iter, "(ii@ay)", &w, &h, &pixels)) {
        if (w < 1 || h < 1 || w > MAX_ICON_PX || h > MAX_ICON_PX ||
            g_variant_get_size(pixels) != 4*w*h || ABS(w - icon->tray->size) >= distance)
            continue;
        distance = ABS(w - icon->tray->size);
        g_autoptr(GBytes) data = g_variant_get_data_as_bytes(pixels);
        g_autoptr(GdkTexture) texture = gdk_memory_texture_new(w, h,
            GDK_MEMORY_A8R8G8B8, data, 4*w);
        gtk_image_set_from_paintable(GTK_IMAGE(icon->image), GDK_PAINTABLE(texture));
    }
}

static void properties_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    g_autoptr(GtkWidget) button = take_widget(data);
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
    Icon *icon = button ? g_object_get_data(G_OBJECT(button), "icon") : NULL;
    if (!icon || !reply)
        return;
    g_autoptr(GVariant) props = g_variant_get_child_value(reply, 0);
    const char *status = NULL, *title = NULL, *name = NULL;
    g_variant_lookup(props, "Status", "&s", &status);
    g_variant_lookup(props, "Title", "&s", &title);
    g_clear_pointer(&icon->menu_path, g_free);
    g_variant_lookup(props, "Menu", "o", &icon->menu_path);
    if (equal(icon->menu_path, "/"))
        g_clear_pointer(&icon->menu_path, g_free);
    icon->menu_only = FALSE;
    g_variant_lookup(props, "ItemIsMenu", "b", &icon->menu_only);
    gtk_widget_set_visible(button, !equal(status, "Passive"));
    gtk_widget_set_tooltip_text(button, title);
    gboolean attention = equal(status, "NeedsAttention");
    if (attention)
        g_variant_lookup(props, "AttentionIconName", "&s", &name);
    if (!name || !*name)
        g_variant_lookup(props, "IconName", "&s", &name);
    if (name && *name && gtk_icon_theme_has_icon(gtk_icon_theme_get_for_display(
            gtk_widget_get_display(button)), name)) {
        gtk_image_set_from_icon_name(GTK_IMAGE(icon->image), name);
    } else {
        g_autoptr(GVariant) pixels = g_variant_lookup_value(props, "IconPixmap", G_VARIANT_TYPE("a(iiay)"));
        if (pixels)
            icon_pixmap(icon, pixels);
    }
}

static void refresh_icon(Icon *icon)
{
    g_dbus_connection_call(icon->tray->bus, icon->service, icon->path,
        "org.freedesktop.DBus.Properties", "GetAll", g_variant_new("(s)", ITEM),
        G_VARIANT_TYPE("(a{sv})"), G_DBUS_CALL_FLAGS_NO_AUTO_START, DBUS_TIMEOUT_MS, NULL,
        properties_ready, weak_widget(icon->button));
}

static void changed(GDBusConnection *bus, const char *sender, const char *path,
    const char *iface, const char *signal, GVariant *args, gpointer data)
{
    refresh_icon(data);
}

static void menu_action(GSimpleAction *action, GVariant *parameter, Icon *icon)
{
    int id = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(action), "id"));
    if (icon->menu_path)
        g_dbus_connection_call(icon->tray->bus, icon->service, icon->menu_path, DBUS_MENU,
            "Event", g_variant_new("(isvu)", id, "clicked", g_variant_new_int32(0),
            (guint32)(g_get_monotonic_time() / G_TIME_SPAN_MILLISECOND)), NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START,
            DBUS_TIMEOUT_MS, NULL, NULL, NULL);
}

static GMenu *menu_model(Icon *icon, GVariant *children, GSimpleActionGroup *actions, guint depth)
{
    GMenu *menu = g_menu_new();
    GMenu *section = g_menu_new();
    GVariantIter iter;
    GVariant *item;
    g_variant_iter_init(&iter, children);
    while (g_variant_iter_loop(&iter, "v", &item)) {
        if (!g_variant_is_of_type(item, G_VARIANT_TYPE("(ia{sv}av)")))
            continue;
        int id;
        g_autoptr(GVariant) props = NULL;
        g_autoptr(GVariant) sub = NULL;
        g_variant_get(item, "(i@a{sv}@av)", &id, &props, &sub);
        const char *type = NULL, *label = NULL;
        gboolean visible = TRUE, enabled = TRUE;
        g_variant_lookup(props, "visible", "b", &visible);
        if (!visible)
            continue;
        g_variant_lookup(props, "type", "&s", &type);
        if (equal(type, "separator")) {
            if (g_menu_model_get_n_items(G_MENU_MODEL(section)))
                g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
            g_object_unref(section);
            section = g_menu_new();
            continue;
        }
        if (!g_variant_lookup(props, "label", "&s", &label))
            continue;
        if (g_variant_n_children(sub) && depth < MENU_DEPTH) {
            g_autoptr(GMenu) submenu = menu_model(icon, sub, actions, depth + 1);
            g_menu_append_submenu(section, label, G_MENU_MODEL(submenu));
            continue;
        }
        g_autofree char *name = g_strdup_printf("item%d", id);
        g_autofree char *detailed = g_strconcat("tray.", name, NULL);
        g_autoptr(GSimpleAction) action = g_simple_action_new(name, NULL);
        g_variant_lookup(props, "enabled", "b", &enabled);
        g_simple_action_set_enabled(action, enabled);
        g_object_set_data(G_OBJECT(action), "id", GINT_TO_POINTER(id));
        g_signal_connect(action, "activate", G_CALLBACK(menu_action), icon);
        g_action_map_add_action(G_ACTION_MAP(actions), G_ACTION(action));
        g_menu_append(section, label, detailed);
    }
    if (g_menu_model_get_n_items(G_MENU_MODEL(section)))
        g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
    g_object_unref(section);
    return menu;
}

static void layout_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    g_autoptr(GtkWidget) button = take_widget(data);
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
    Icon *icon = button ? g_object_get_data(G_OBJECT(button), "icon") : NULL;
    if (!icon || !reply || !gtk_widget_get_mapped(button))
        return;
    g_autoptr(GVariant) root = g_variant_get_child_value(reply, 1);
    g_autoptr(GVariant) children = g_variant_get_child_value(root, 2);
    g_autoptr(GSimpleActionGroup) actions = g_simple_action_group_new();
    g_autoptr(GMenu) model = menu_model(icon, children, actions, 0);
    if (!g_menu_model_get_n_items(G_MENU_MODEL(model)))
        return;
    if (icon->menu)
        gtk_widget_unparent(icon->menu);
    icon->menu = gtk_popover_menu_new_from_model(G_MENU_MODEL(model));
    gtk_widget_insert_action_group(icon->menu, "tray", G_ACTION_GROUP(actions));
    gtk_widget_set_parent(icon->menu, button);
    gtk_popover_set_position(GTK_POPOVER(icon->menu), icon->tray->side);
    gtk_popover_popup(GTK_POPOVER(icon->menu));
}

static void click(GtkGestureClick *gesture, int count, double x, double y, Icon *icon)
{
    guint button = gtk_gesture_single_get_current_button(GTK_GESTURE_SINGLE(gesture));
    if (icon->menu_path && (button == GDK_BUTTON_SECONDARY ||
            (button == GDK_BUTTON_PRIMARY && icon->menu_only))) {
        g_dbus_connection_call(icon->tray->bus, icon->service, icon->menu_path, DBUS_MENU,
            "AboutToShow", g_variant_new("(i)", 0), NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START,
            DBUS_TIMEOUT_MS, NULL, NULL, NULL);
        g_dbus_connection_call(icon->tray->bus, icon->service, icon->menu_path, DBUS_MENU,
            "GetLayout", g_variant_new("(iias)", 0, MENU_DEPTH, NULL),
            G_VARIANT_TYPE("(u(ia{sv}av))"), G_DBUS_CALL_FLAGS_NO_AUTO_START, DBUS_TIMEOUT_MS,
            NULL, layout_ready, weak_widget(icon->button));
        return;
    }
    const char *method = button == GDK_BUTTON_SECONDARY ? "ContextMenu" :
        button == GDK_BUTTON_MIDDLE ? "SecondaryActivate" : "Activate";
    g_dbus_connection_call(icon->tray->bus, icon->service, icon->path, ITEM,
        method, g_variant_new("(ii)", 0, 0), NULL, G_DBUS_CALL_FLAGS_NO_AUTO_START,
        DBUS_TIMEOUT_MS, NULL, NULL, NULL);
}

static void lost_icon(GDBusConnection *bus, const char *name, gpointer data)
{
    Icon *icon = data;
    if (icon->tray->primary)
        g_dbus_connection_emit_signal(bus, NULL, WATCHER_PATH, WATCHER,
            "StatusNotifierItemUnregistered", g_variant_new("(s)", icon->id), NULL);
    g_hash_table_remove(icon->tray->items, icon->id);
}

static void free_icon(gpointer data)
{
    Icon *icon = data;
    g_bus_unwatch_name(icon->watch);
    g_dbus_connection_signal_unsubscribe(icon->tray->bus, icon->signals);
    g_object_set_data(G_OBJECT(icon->button), "icon", NULL);
    if (icon->menu)
        gtk_widget_unparent(icon->menu);
    g_free(icon->menu_path);
    if (gtk_widget_get_parent(icon->button))
        gtk_box_remove(GTK_BOX(icon->tray->box), icon->button);
    g_object_unref(icon->button);
    g_free(icon->service);
    g_free(icon->path);
    g_free(icon->id);
    g_free(icon);
}

static void add_icon(Tray *tray, const char *id)
{
    if (g_hash_table_contains(tray->items, id))
        return;
    const char *path = strchr(id, '/');
    g_autofree char *name = path ? g_strndup(id, path - id) : g_strdup(id);
    if (!g_dbus_is_name(name) || (path && !g_variant_is_object_path(path)))
        return;
    Icon *icon = g_new0(Icon, 1);
    icon->tray = tray;
    icon->id = g_strdup(id);
    icon->service = g_strdup(name);
    icon->path = g_strdup(path ? path : "/StatusNotifierItem");
    icon->button = g_object_ref_sink(gtk_button_new());
    icon->image = gtk_image_new_from_icon_name("application-x-executable");
    gtk_image_set_pixel_size(GTK_IMAGE(icon->image), tray->size);
    gtk_button_set_has_frame(GTK_BUTTON(icon->button), FALSE);
    gtk_button_set_child(GTK_BUTTON(icon->button), icon->image);
    g_object_set_data(G_OBJECT(icon->button), "icon", icon);
    GtkGesture *gesture = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(gesture), 0);
    g_signal_connect(gesture, "pressed", G_CALLBACK(click), icon);
    gtk_widget_add_controller(icon->button, GTK_EVENT_CONTROLLER(gesture));
    gtk_box_append(GTK_BOX(tray->box), icon->button);
    g_hash_table_insert(tray->items, icon->id, icon);
    icon->signals = g_dbus_connection_signal_subscribe(tray->bus, name, ITEM, NULL,
        icon->path, NULL, 0, changed, icon, NULL);
    icon->watch = g_bus_watch_name_on_connection(tray->bus, name, 0, NULL, lost_icon, icon, NULL);
    refresh_icon(icon);
}

static GVariant *property(GDBusConnection *bus, const char *sender, const char *path,
    const char *iface, const char *key, GError **error, gpointer data)
{
    Tray *tray = data;
    if (equal(key, "ProtocolVersion"))
        return g_variant_new_int32(0);
    if (equal(key, "IsStatusNotifierHostRegistered"))
        return g_variant_new_boolean(TRUE);
    GVariantBuilder items;
    g_variant_builder_init(&items, G_VARIANT_TYPE("as"));
    GHashTableIter iter;
    gpointer id;
    g_hash_table_iter_init(&iter, tray->items);
    while (g_hash_table_iter_next(&iter, &id, NULL))
        g_variant_builder_add(&items, "s", id);
    return g_variant_builder_end(&items);
}

static void registration(GDBusConnection *bus, const char *sender, const char *path,
    const char *iface, const char *method, GVariant *args,
    GDBusMethodInvocation *call, gpointer data)
{
    Tray *tray = data;
    const char *name;
    g_variant_get(args, "(&s)", &name);
    if (equal(method, "RegisterStatusNotifierItem")) {
        g_autofree char *id = *name == '/' ? g_strconcat(sender, name, NULL) :
            g_strconcat(name, "/StatusNotifierItem", NULL);
        add_icon(tray, id);
        if (g_hash_table_contains(tray->items, id))
            g_dbus_connection_emit_signal(bus, NULL, path, iface,
                "StatusNotifierItemRegistered", g_variant_new("(s)", id), NULL);
    } else {
        g_dbus_connection_emit_signal(bus, NULL, path, iface,
            "StatusNotifierHostRegistered", NULL, NULL);
    }
    g_dbus_method_invocation_return_value(call, NULL);
}

static void items_ready(GObject *source, GAsyncResult *result, gpointer data)
{
    g_autoptr(GtkWidget) box = take_widget(data);
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, NULL);
    Tray *tray = box ? g_object_get_data(G_OBJECT(box), "notifier") : NULL;
    if (!tray || !reply)
        return;
    g_autoptr(GVariant) list = NULL;
    g_variant_get(reply, "(v)", &list);
    if (!g_variant_is_of_type(list, G_VARIANT_TYPE("as")))
        return;
    GVariantIter iter;
    const char *id;
    g_variant_iter_init(&iter, list);
    while (g_variant_iter_next(&iter, "&s", &id))
        add_icon(tray, id);
}

static void signal_received(GDBusConnection *bus, const char *sender, const char *path,
    const char *iface, const char *signal, GVariant *args, gpointer data)
{
    Tray *tray = data;
    if (!g_variant_is_of_type(args, G_VARIANT_TYPE("(s)")))
        return;
    const char *id;
    g_variant_get(args, "(&s)", &id);
    if (equal(signal, "StatusNotifierItemRegistered"))
        add_icon(tray, id);
    else if (equal(signal, "StatusNotifierItemUnregistered"))
        g_hash_table_remove(tray->items, id);
}

static void watcher_ready(GDBusConnection *bus, const char *name, const char *owner, gpointer data)
{
    Tray *tray = data;
    tray->primary = equal(owner, g_dbus_connection_get_unique_name(bus));
    g_dbus_connection_call(bus, WATCHER, WATCHER_PATH, WATCHER, "RegisterStatusNotifierHost",
        g_variant_new("(s)", tray->host_name), NULL, 0, DBUS_TIMEOUT_MS, NULL, NULL, NULL);
    g_dbus_connection_call(bus, WATCHER, WATCHER_PATH, "org.freedesktop.DBus.Properties",
        "Get", g_variant_new("(ss)", WATCHER, "RegisteredStatusNotifierItems"),
        G_VARIANT_TYPE("(v)"), 0, DBUS_TIMEOUT_MS, NULL, items_ready, weak_widget(tray->box));
}

static void tray_destroy(gpointer data)
{
    Tray *tray = data;
    g_bus_unwatch_name(tray->watch);
    g_bus_unown_name(tray->host);
    g_bus_unown_name(tray->owner);
    g_dbus_connection_signal_unsubscribe(tray->bus, tray->signals);
    g_dbus_connection_unregister_object(tray->bus, tray->registration);
    g_hash_table_destroy(tray->items);
    g_object_unref(tray->bus);
    g_free(tray->host_name);
    g_free(tray);
}

GtkWidget *notifier_new(Panel *p)
{
    static const GDBusInterfaceVTable vtable = { registration, property, NULL };
    if (p->tray)
        return NULL;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus)
        return NULL;
    g_autoptr(GDBusNodeInfo) node = g_dbus_node_info_new_for_xml(watcher_xml, NULL);
    Tray *tray = g_new0(Tray, 1);
    tray->registration = g_dbus_connection_register_object(bus, WATCHER_PATH, node->interfaces[0],
        &vtable, tray, NULL, NULL);
    if (!tray->registration) {
        g_object_unref(bus);
        g_free(tray);
        return NULL;
    }
    p->tray = tray;
    tray->size = p->icon_size;
    tray->side = p->popup_side;
    tray->bus = bus;
    tray->items = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, free_icon);
    tray->box = gtk_box_new(p->orientation, 1);
    g_object_set_data_full(G_OBJECT(tray->box), "notifier", tray, tray_destroy);
    tray->host_name = g_strdup_printf("org.kde.StatusNotifierHost.fbpanel%d", getpid());
    tray->host = g_bus_own_name_on_connection(bus, tray->host_name, 0, NULL, NULL, NULL, NULL);
    tray->owner = g_bus_own_name_on_connection(bus, WATCHER, 0, NULL, NULL, NULL, NULL);
    tray->signals = g_dbus_connection_signal_subscribe(bus, WATCHER, WATCHER, NULL,
        WATCHER_PATH, NULL, 0, signal_received, tray, NULL);
    tray->watch = g_bus_watch_name_on_connection(bus, WATCHER, 0, watcher_ready, NULL, tray, NULL);
    return tray->box;
}
