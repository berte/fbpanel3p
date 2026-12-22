/* SPDX-License-Identifier: GPL-2.0-only */

#include "fbpanel.h"
#include "../plugins/dclock/glyphs.h"

#ifdef WAYLAND
#include <gdk/wayland/gdkwayland.h>
#endif
#include "../plugins/volume/volume.h"

#define CLOCK_ROW_GAP 3

xconf *xconf_new_from_systemmenu(void);

static char *expand_home(const char *s)
{
    return g_str_has_prefix(s, "~/") ? g_build_filename(g_get_home_dir(), s + 2, NULL) : g_strdup(s);
}

void launch(const char *command)
{
    if (!command || !*command)
        return;
#ifdef WAYLAND
    if (GDK_IS_WAYLAND_DISPLAY(gdk_display_get_default())) {
        if (g_str_has_suffix(command, "/fbpanel3/xlogout")) {
            if (!g_getenv("SWAYSOCK"))
                return;
            command = "swaymsg exit";
        } else if (equal(command, "slock")) {
            command = "swaylock";
        } else if (equal(command, "x-terminal")) {
            command = "foot";
        }
    }
#endif
    g_autofree char *cmd = expand_home(command);
    g_autoptr(GError) error = NULL;
    if (!g_spawn_command_line_async(cmd, &error))
        g_printerr("fbpanel4: %s\n", error->message);
}

GtkWidget *panel_image(xconf *config, const char *fallback, int size)
{
    const char *file = value(config, "image", NULL);
    const char *icon = value(config, "icon", file ? NULL : fallback);
    GtkIconTheme *theme = gtk_icon_theme_get_for_display(gdk_display_get_default());
    GtkWidget *image;
    if (icon && ((!file && !equal(icon, "logo")) || gtk_icon_theme_has_icon(theme, icon))) {
        image = gtk_image_new_from_icon_name(icon);
    } else if (file || equal(icon, "logo")) {
        g_autofree char *path = expand_home(file ? file : DATADIR "/images/logo.png");
        image = gtk_image_new_from_file(path);
    } else {
        image = gtk_image_new_from_icon_name("image-missing");
    }
    gtk_image_set_pixel_size(GTK_IMAGE(image), size);
    return image;
}

static void action_clicked(GtkButton *button, gpointer data)
{
    launch(data);
}

static void menu_run(GSimpleAction *action, GVariant *parameter, Panel *p)
{
    launch(g_variant_get_string(parameter, NULL));
}

static void menu_items(GMenu *menu, xconf *config, guint depth)
{
    const guint max_depth = 32;
    if (depth >= max_depth)
        return;
    GMenu *section = g_menu_new();
    for (GSList *l = config ? config->sons : NULL; l; l = l->next) {
        xconf *item = l->data;
        if (equal(item->name, "separator") || equal(item->name, "systemmenu") ||
            equal(item->name, "include")) {
            if (g_menu_model_get_n_items(G_MENU_MODEL(section)))
                g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
            g_object_unref(section);
            section = g_menu_new();
            if (equal(item->name, "systemmenu")) {
                xconf *apps = xconf_new_from_systemmenu();
                menu_items(menu, apps, depth + 1);
                xconf_del(apps, FALSE);
            } else if (equal(item->name, "include") && item->value) {
                g_autofree char *path = expand_home(item->value);
                xconf *items = xconf_new_from_file(path, "include");
                menu_items(menu, items, depth + 1);
                xconf_del(items, FALSE);
            }
            continue;
        }
        if (!equal(item->name, "item") && !equal(item->name, "menu"))
            continue;
        const char *name = value(item, "name", "");
        GMenuItem *entry;
        if (equal(item->name, "menu")) {
            GMenu *sub = g_menu_new();
            menu_items(sub, item, depth + 1);
            entry = g_menu_item_new_submenu(name, G_MENU_MODEL(sub));
            g_object_unref(sub);
        } else {
            entry = g_menu_item_new(name, NULL);
            if (equal(value(item, "command", ""), "configure"))
                g_menu_item_set_detailed_action(entry, "panel.settings");
            else
                g_menu_item_set_action_and_target(entry, "panel.launch", "s",
                    value(item, "action", ""));
        }
        const char *icon = value(item, "icon", NULL);
        const char *file = value(item, "image", NULL);
        if (file || icon) {
            g_autoptr(GIcon) gicon = NULL;
            if (file) {
                g_autofree char *path = expand_home(file);
                g_autoptr(GFile) f = g_file_new_for_path(path);
                gicon = g_file_icon_new(f);
            } else {
                gicon = g_themed_icon_new(icon);
            }
            g_menu_item_set_icon(entry, gicon);
        }
        g_menu_append_item(section, entry);
        g_object_unref(entry);
    }
    if (g_menu_model_get_n_items(G_MENU_MODEL(section)))
        g_menu_append_section(menu, NULL, G_MENU_MODEL(section));
    g_object_unref(section);
}

static void create_menu(GtkMenuButton *button, gpointer data)
{
    GMenu *menu = g_menu_new();
    menu_items(menu, data, 0);
    gtk_menu_button_set_menu_model(button, G_MENU_MODEL(menu));
    g_object_unref(menu);
}

static void invalidate_menu(GAppInfoMonitor *monitor, GtkMenuButton *button)
{
    gtk_menu_button_set_menu_model(button, NULL);
}

static void avatar_loaded(GObject *source, GAsyncResult *result, gpointer data)
{
    GWeakRef *ref = data;
    g_autoptr(GtkImage) image = g_weak_ref_get(ref);
    g_weak_ref_clear(ref);
    g_free(ref);
    g_autoptr(GBytes) bytes = g_file_load_bytes_finish(G_FILE(source), result, NULL, NULL);
    if (bytes && image) {
        g_autoptr(GdkTexture) avatar = gdk_texture_new_from_bytes(bytes, NULL);
        if (avatar)
            gtk_image_set_from_paintable(image, GDK_PAINTABLE(avatar));
    }
}

static void load_avatar(GtkWidget *image, const char *email, int size)
{
    if (!email || !*email)
        return;
    g_autofree char *address = g_ascii_strdown(email, -1);
    g_autofree char *hash = g_compute_checksum_for_string(G_CHECKSUM_MD5, g_strstrip(address), -1);
    g_autofree char *url = g_strdup_printf("https://www.gravatar.com/avatar/%s?s=%d&d=404", hash, size);
    g_autoptr(GFile) file = g_file_new_for_uri(url);
    GWeakRef *ref = g_new(GWeakRef, 1);
    g_weak_ref_init(ref, image);
    g_file_load_bytes_async(file, NULL, avatar_loaded, ref);
}

static GtkWidget *menu_new(Panel *p, xconf *config, gboolean user)
{
    GtkWidget *w = gtk_menu_button_new();
    gtk_menu_button_set_has_frame(GTK_MENU_BUTTON(w), FALSE);
    GtkWidget *image = panel_image(config, user ? "avatar-default" : "logo", p->icon_size);
    gtk_menu_button_set_child(GTK_MENU_BUTTON(w), image);
    if (user)
        load_avatar(image, value(config, "gravataremail", NULL), p->icon_size);
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(w),
        p->popup_side == GTK_POS_LEFT ? GTK_ARROW_LEFT :
        p->popup_side == GTK_POS_RIGHT ? GTK_ARROW_RIGHT :
        p->popup_side == GTK_POS_TOP ? GTK_ARROW_UP : GTK_ARROW_DOWN);
    GSimpleActionGroup *group = g_simple_action_group_new();
    GSimpleAction *run = g_simple_action_new("launch", G_VARIANT_TYPE_STRING);
    GSimpleAction *settings = g_simple_action_new("settings", NULL);
    g_signal_connect(run, "activate", G_CALLBACK(menu_run), p);
    g_signal_connect_swapped(settings, "activate", G_CALLBACK(show_settings), p);
    g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(run));
    g_action_map_add_action(G_ACTION_MAP(group), G_ACTION(settings));
    gtk_widget_insert_action_group(w, "panel", G_ACTION_GROUP(group));
    g_object_unref(group);
    g_object_unref(run);
    g_object_unref(settings);
    gtk_menu_button_set_create_popup_func(GTK_MENU_BUTTON(w), create_menu, config, NULL);
    GAppInfoMonitor *monitor = g_app_info_monitor_get();
    g_signal_connect_object(monitor, "changed", G_CALLBACK(invalidate_menu), w, 0);
    g_object_set_data_full(G_OBJECT(w), "monitor", monitor, g_object_unref);
    return w;
}

static gboolean drop_files(GtkDropTarget *target, const GValue *value, double x,
    double y, gpointer command)
{
    GdkFileList *list = g_value_get_boxed(value);
    GString *cmd = g_string_new(command);
    for (GSList *l = gdk_file_list_get_files(list); l; l = l->next) {
        g_autofree char *path = g_file_get_path(l->data);
        if (!path)
            continue;
        g_autofree char *arg = g_shell_quote(path);
        g_string_append_printf(cmd, " %s", arg);
    }
    launch(cmd->str);
    g_string_free(cmd, TRUE);
    return TRUE;
}

static GtkWidget *launchbar(Panel *p, xconf *config)
{
    GtkWidget *grid = gtk_grid_new();
    int lines = MAX(1, p->size / p->icon_size);
    for (int i = 0; ; i++) {
        xconf *item = xconf_find(config, "button", i);
        if (!item)
            break;
        GtkWidget *button = gtk_button_new();
        gtk_button_set_has_frame(GTK_BUTTON(button), FALSE);
        gtk_button_set_child(GTK_BUTTON(button), panel_image(item, NULL, p->icon_size));
        const char *action = value(item, "action", "");
        gtk_widget_set_tooltip_text(button, value(item, "tooltip", action));
        g_signal_connect(button, "clicked", G_CALLBACK(action_clicked), (gpointer)action);
        GtkDropTarget *target = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
        g_signal_connect(target, "drop", G_CALLBACK(drop_files), (gpointer)action);
        gtk_widget_add_controller(button, GTK_EVENT_CONTROLLER(target));
        gtk_grid_attach(GTK_GRID(grid), button, horizontal(p) ? i/lines : i%lines,
            horizontal(p) ? i%lines : i/lines, 1, 1);
    }
    return grid;
}

typedef struct {
    GtkWidget *button, *label;
    guint timer;
    const char *format, *tooltip;
    gboolean digital;
    GdkRGBA color;
    GdkPixbuf *glyphs;
    GdkPixbuf *digits;
    char *last;
} Clock;

static void clock_free(gpointer data)
{
    Clock *clock = data;
    g_source_remove(clock->timer);
    g_clear_object(&clock->glyphs);
    g_clear_object(&clock->digits);
    g_free(clock->last);
    g_free(clock);
}

static void digital_time(Clock *clock, const char *text)
{
    int x = 0, y = 0;
    gdk_pixbuf_fill(clock->digits, 0);
    for (const char *c = text; *c; c++) {
        if (*c == '\n') {
            x = 0;
            y += DIGIT_HEIGHT + CLOCK_ROW_GAP;
            continue;
        }
        int width = *c == ':' ? COLON_WIDTH : DIGIT_WIDTH;
        int digit = *c == ':' ? COLON_INDEX : *c - '0';
        if (digit >= 0 && digit <= COLON_INDEX)
            gdk_pixbuf_copy_area(clock->glyphs, digit * GLYPH_STRIDE, 0,
                width, DIGIT_HEIGHT, clock->digits, x, y);
        x += width;
    }
    GdkTexture *texture = gdk_texture_new_for_pixbuf(clock->digits);
    gtk_picture_set_paintable(GTK_PICTURE(clock->label), GDK_PAINTABLE(texture));
    g_object_unref(texture);
}

static gboolean clock_update(gpointer data)
{
    Clock *clock = data;
    g_autoptr(GDateTime) now = g_date_time_new_now_local();
    g_autofree char *text = g_date_time_format(now, clock->format);
    if (text && g_strcmp0(text, clock->last)) {
        if (clock->digital)
            digital_time(clock, text);
        else
            gtk_label_set_markup(GTK_LABEL(clock->label), text);
        g_free(clock->last);
        clock->last = g_strdup(text);
    }
    if (clock->tooltip) {
        g_autofree char *tip = g_date_time_format(now, clock->tooltip);
        gtk_widget_set_tooltip_text(clock->button, tip);
    }
    return G_SOURCE_CONTINUE;
}

static GtkWidget *clock_new(Panel *p, xconf *config, gboolean digital)
{
    Clock *clock = g_new0(Clock, 1);
    const char *action = value(config, "action", NULL);
    gboolean seconds = flag(config, "showseconds", FALSE);
    int fields = seconds ? 3 : 2;
    int width = clock_line_width(fields);
    gboolean vertical = !horizontal(p) && p->size < width;
    gboolean twelve = number(config, "hoursview", 24) == 12;
    if (digital)
        clock->glyphs = gdk_pixbuf_new_from_file(DATADIR "/images/dclock_glyphs.png", NULL);
    clock->digital = clock->glyphs != NULL;
    if (clock->digital) {
        clock->format = vertical ?
            (twelve ? (seconds ? "%I\n%M\n%S" : "%I\n%M") : (seconds ? "%H\n%M\n%S" : "%H\n%M")) :
            (twelve ? (seconds ? "%I:%M:%S" : "%I:%M") : (seconds ? "%H:%M:%S" : "%H:%M"));
        clock->digits = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8,
            vertical ? CLOCK_PAIR_WIDTH : width,
            vertical ? fields * DIGIT_HEIGHT + (fields - 1) * CLOCK_ROW_GAP : DIGIT_HEIGHT);
        if (gdk_rgba_parse(&clock->color, value(config, "color", ""))) {
            GdkPixbuf *g = clock->glyphs;
            for (int y = 0; y < gdk_pixbuf_get_height(g); y++) {
                guchar *pixel = gdk_pixbuf_get_pixels(g) + y * gdk_pixbuf_get_rowstride(g);
                for (int x = 0; x < gdk_pixbuf_get_width(g); x++, pixel += gdk_pixbuf_get_n_channels(g)) {
                    if (pixel[0] || pixel[1] || pixel[2]) {
                        pixel[0] = clock->color.red * 255;
                        pixel[1] = clock->color.green * 255;
                        pixel[2] = clock->color.blue * 255;
                    }
                }
            }
        }
        clock->label = gtk_picture_new();
        gtk_widget_set_size_request(clock->label, gdk_pixbuf_get_width(clock->digits),
            gdk_pixbuf_get_height(clock->digits));
        gtk_widget_set_halign(clock->label, GTK_ALIGN_CENTER);
        gtk_widget_set_valign(clock->label, GTK_ALIGN_CENTER);
    } else {
        clock->format = value(config, "clockfmt", "%H:%M");
        clock->label = gtk_label_new(NULL);
    }
    if (flag(config, "showtooltip", TRUE))
        clock->tooltip = value(config, "tooltipfmt", "%A %x");
    if (!action && flag(config, "showcalendar", TRUE)) {
        clock->button = gtk_menu_button_new();
        gtk_menu_button_set_has_frame(GTK_MENU_BUTTON(clock->button), FALSE);
        gtk_menu_button_set_child(GTK_MENU_BUTTON(clock->button), clock->label);
        GtkWidget *popup = gtk_popover_new();
        gtk_popover_set_child(GTK_POPOVER(popup), gtk_calendar_new());
        gtk_menu_button_set_popover(GTK_MENU_BUTTON(clock->button), popup);
        gtk_popover_set_position(GTK_POPOVER(popup), p->popup_side);
    } else {
        clock->button = gtk_button_new();
        gtk_button_set_has_frame(GTK_BUTTON(clock->button), FALSE);
        gtk_button_set_child(GTK_BUTTON(clock->button), clock->label);
        g_signal_connect(clock->button, "clicked", G_CALLBACK(action_clicked), (gpointer)action);
    }
    clock_update(clock);
    clock->timer = g_timeout_add_seconds(1, clock_update, clock);
    g_object_set_data_full(G_OBJECT(clock->button), "clock", clock, clock_free);
    return clock->button;
}

GtkWidget *make_widget(Panel *p, const char *type, xconf *config)
{
    GtkWidget *w;
    if (equal(type, "space")) {
        w = gtk_box_new(p->orientation, 0);
        request_length(p, w, MAX(0, number(config, "size", 1)));
    } else if (equal(type, "separator")) {
        w = gtk_separator_new(horizontal(p) ? GTK_ORIENTATION_VERTICAL : GTK_ORIENTATION_HORIZONTAL);
    } else if (equal(type, "menu") || equal(type, "user")) {
        w = menu_new(p, config, equal(type, "user"));
    } else if (equal(type, "launchbar")) {
        w = launchbar(p, config);
    } else if (equal(type, "image")) {
        w = panel_image(config, NULL, p->icon_size);
    } else if (equal(type, "dclock") || equal(type, "tclock")) {
        w = clock_new(p, config, equal(type, "dclock"));
    } else if (equal(type, "volume")) {
#ifdef SOUND
        w = volume_new(p->icon_size, p->popup_side);
#else
        return NULL;
#endif
    } else if (equal(type, "tray") || equal(type, "systray")) {
        w = p->backend->tray(p);
    } else if (equal(type, "taskbar") || equal(type, "pager") || equal(type, "wincmd") ||
               equal(type, "deskno") || equal(type, "deskno2") || equal(type, "icons")) {
        w = p->backend->desktop(p, type, config);
    } else {
        w = monitor_new(p, type, config);
    }
    if (w && value(config, "tooltip", NULL))
        gtk_widget_set_tooltip_text(w, value(config, "tooltip", ""));
    return w;
}
