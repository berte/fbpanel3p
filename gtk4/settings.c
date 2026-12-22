/* SPDX-License-Identifier: GPL-2.0-only */

#include "fbpanel.h"

#define SETTINGS_WIDTH_PX 490
#define SETTINGS_HEIGHT_PX 610
#define SETTINGS_MARGIN 16
#define GRID_ROW_GAP 8
#define GRID_COLUMN_GAP 14
#define SECTION_GAP 12
#define BUTTON_GAP 8
#define MONITOR_LIMIT 64
#define GEOMETRY_LIMIT_PX 32768
#define DEFAULT_ICON_PX 32
#define SPACING_LIMIT_PX 100

typedef struct {
    Panel *panel;
    xconf *copy;
    char **lines;
    int global_end;
    GtkWidget *plugins, *editor, *error;
} Settings;

static void settings_free(gpointer data)
{
    Settings *s = data;
    xconf_del(s->copy, FALSE);
    g_strfreev(s->lines);
    g_free(s);
}

static void number_changed(GtkSpinButton *spin, xconf *item)
{
    xconf_set_int(item, gtk_spin_button_get_value_as_int(spin));
}

static void check_changed(GtkCheckButton *button, xconf *item)
{
    xconf_set_value(item, gtk_check_button_get_active(button) ? "true" : "false");
}

static void choice_changed(GtkDropDown *select, GParamSpec *spec, xconf *item)
{
    GtkStringObject *choice = gtk_drop_down_get_selected_item(select);
    if (choice)
        xconf_set_value(item, (char *)gtk_string_object_get_string(choice));
}

static void color_changed(GtkColorButton *button, xconf *global)
{
    GdkRGBA c;
    gtk_color_chooser_get_rgba(GTK_COLOR_CHOOSER(button), &c);
    char str[sizeof("#rrggbb")];
    g_snprintf(str, sizeof(str), "#%02x%02x%02x", (int)(c.red*255+.5),
        (int)(c.green*255+.5), (int)(c.blue*255+.5));
    xconf_set_value(xconf_get(global, "tintcolor"), str);
    xconf_set_int(xconf_get(global, "alpha"), (int)(c.alpha*255+.5));
}

static GtkWidget *scrolled(GtkWidget *child)
{
    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), child);
    return scroll;
}

static GtkWidget *panel_options(Settings *s)
{
    xconf *g = xconf_find(s->copy, "global", 0);
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), GRID_ROW_GAP);
    gtk_grid_set_column_spacing(GTK_GRID(grid), GRID_COLUMN_GAP);
    const struct {
        char *label, *key, *choices;
        int initial, min, max;
    } fields[] = {
        {"Panel edge", "edge", "bottom|top|left|right"},
        {"Alignment", "allign", "center|left|right"},
        {"Width mode", "widthtype", "percent|pixel|request"},
        {"Width", "width", NULL, 100, 1, GEOMETRY_LIMIT_PX},
        {"Height", "height", NULL, PANEL_HEIGHT_DEFAULT, PANEL_HEIGHT_MIN, PANEL_HEIGHT_MAX},
        {"Monitor", "monitor", NULL, 0, 0, MONITOR_LIMIT - 1},
        {"X margin", "xmargin", NULL, 0, 0, GEOMETRY_LIMIT_PX},
        {"Y margin", "ymargin", NULL, 0, 0, GEOMETRY_LIMIT_PX},
        {"Spacing", "spacing", NULL, 0, 0, SPACING_LIMIT_PX},
        {"Maximum icon size", "maxelemheight", NULL, DEFAULT_ICON_PX, PANEL_HEIGHT_MIN, PANEL_HEIGHT_MAX},
        {"Reserve screen space", "setpartialstrut", NULL, 1},
        {"Set dock type", "setdocktype", NULL, 1},
        {"Set layer", "setlayer"},
        {"Layer", "layer", "above|below"},
        {"Transparency", "transparent"},
        {"Tint and opacity", "tintcolor"},
        {"Round corners", "roundcorners"},
        {"Corner radius", "roundcornersradius", NULL, PANEL_CORNER_RADIUS, 0, PANEL_HEIGHT_MAX / 2},
        {"Autohide", "autohide"},
        {"Height when hidden", "heightwhenhidden", NULL, PANEL_HIDDEN_HEIGHT, 1, PANEL_HEIGHT_MAX},
    };
    for (guint i = 0; i < G_N_ELEMENTS(fields); i++) {
        char *key = fields[i].key;
        GtkWidget *label = gtk_label_new(fields[i].label);
        GtkWidget *w;
        gtk_label_set_xalign(GTK_LABEL(label), 0);
        gtk_widget_set_hexpand(label, TRUE);
        gtk_grid_attach(GTK_GRID(grid), label, 0, i, 1, 1);
        if (fields[i].choices) {
            g_auto(GStrv) choices = g_strsplit(fields[i].choices, "|", -1);
            w = gtk_drop_down_new_from_strings((const char *const *)choices);
            for (int j = 0; choices[j]; j++)
                if (equal(choices[j], value(g, key, "")))
                    gtk_drop_down_set_selected(GTK_DROP_DOWN(w), j);
            g_signal_connect(w, "notify::selected", G_CALLBACK(choice_changed), xconf_get(g, key));
        } else if (fields[i].max) {
            w = gtk_spin_button_new_with_range(fields[i].min, fields[i].max, 1);
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(w), number(g,key,fields[i].initial));
            g_signal_connect(w, "value-changed", G_CALLBACK(number_changed), xconf_get(g,key));
        } else if (equal(key, "tintcolor")) {
            GdkRGBA c;
            if (!gdk_rgba_parse(&c, value(g, key, "white")))
                gdk_rgba_parse(&c, "white");
            c.alpha = CLAMP(number(g, "alpha", PANEL_TINT_ALPHA), 0, 255)/255.;
            w = gtk_color_button_new_with_rgba(&c);
            gtk_color_chooser_set_use_alpha(GTK_COLOR_CHOOSER(w), TRUE);
            g_signal_connect(w, "color-set", G_CALLBACK(color_changed), g);
        } else {
            w = gtk_check_button_new();
            gtk_check_button_set_active(GTK_CHECK_BUTTON(w), flag(g, key, fields[i].initial));
            g_signal_connect(w, "toggled", G_CALLBACK(check_changed), xconf_get(g,key));
        }
        gtk_grid_attach(GTK_GRID(grid), w, 1, i, 1, 1);
    }
    return scrolled(grid);
}

static void cancel(GtkButton *button, Settings *s)
{
    gtk_window_close(GTK_WINDOW(s->panel->settings));
}

static void apply(GtkButton *button, Settings *s)
{
    GtkTextBuffer *buffer = gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->editor));
    GtkTextIter start, end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    g_autofree char *plugins = gtk_text_buffer_get_text(buffer, &start, &end, FALSE);
    g_auto(GStrv) lines = g_strsplit(plugins, "\n", -1);
    int depth = 0;
    for (int i = 0; lines[i]; i++) {
        char *line = g_strstrip(lines[i]);
        if (!*line || *line == '#')
            continue;
        if (equal(line, "}")) {
            if (--depth < 0)
                break;
            continue;
        }
        char *op = line;
        while (g_ascii_isalnum(*op))
            op++;
        while (g_ascii_isspace(*op))
            op++;
        if (*op == '{' && !op[1] && (depth || !g_ascii_strncasecmp(line, "plugin", strlen("plugin"))))
            depth++;
        else if (*op != '=' || !depth) {
            depth = -1;
            break;
        }
    }
    if (depth) {
        gtk_label_set_text(GTK_LABEL(s->error), "Check the plugin blocks and closing braces.");
        return;
    }
    xconf *g = xconf_find(s->copy, "global", 0);
    GString *text = g_string_new(NULL);
    for (int i = 0; i < s->global_end; i++) {
        const char *line = s->lines[i];
        const char *eq = strchr(line, '=');
        if (eq) {
            g_autofree char *key = g_strndup(line, eq - line);
            g_strstrip(key);
            const char *v = value(g, key, NULL);
            if (v && g_strcmp0(v, value(s->panel->global, key, NULL))) {
                g_string_append_printf(text, "%.*s= %s\n", (int)(eq - line), line, v);
                continue;
            }
        }
        g_string_append_printf(text, "%s\n", line);
    }
    for (GSList *l = g->sons; l; l = l->next) {
        xconf *item = l->data;
        if (item->value && !xconf_find(s->panel->global, item->name, 0))
            g_string_append_printf(text, "    %s = %s\n", item->name, item->value);
    }
    g_string_append(text, "}\n");
    g_string_append(text, plugins);
    GError *error = NULL;
    if (g_file_set_contents(panel_get_profile_file(), text->str, text->len, &error)) {
        reload_panel(s->panel);
    } else {
        gtk_label_set_text(GTK_LABEL(s->error), error->message);
        g_error_free(error);
    }
    g_string_free(text, TRUE);
}

static gboolean closed(GtkWindow *window, Panel *p)
{
    p->settings = NULL;
    return FALSE;
}

void show_settings(Panel *p)
{
    if (p->settings) {
        gtk_window_present(GTK_WINDOW(p->settings));
        return;
    }
    Settings *s = g_new0(Settings, 1);
    s->panel = p;
    s->copy = xconf_dup(p->profile);
    GtkWidget *window = p->settings = gtk_window_new();
    gtk_window_set_title(GTK_WINDOW(window), "fbpanel4 settings");
    gtk_window_set_default_size(GTK_WINDOW(window), SETTINGS_WIDTH_PX, SETTINGS_HEIGHT_PX);
    g_object_set_data_full(G_OBJECT(window), "settings", s, settings_free);
    g_signal_connect(window, "close-request", G_CALLBACK(closed), p);
    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, SECTION_GAP);
    gtk_widget_set_margin_start(root, SETTINGS_MARGIN);
    gtk_widget_set_margin_end(root, SETTINGS_MARGIN);
    gtk_widget_set_margin_top(root, SETTINGS_MARGIN);
    gtk_widget_set_margin_bottom(root, SETTINGS_MARGIN);
    gtk_window_set_child(GTK_WINDOW(window), root);
    GtkWidget *stack = gtk_stack_new();
    GtkWidget *switcher = gtk_stack_switcher_new();
    gtk_stack_switcher_set_stack(GTK_STACK_SWITCHER(switcher), GTK_STACK(stack));
    gtk_widget_set_halign(switcher, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(root), switcher);
    gtk_widget_set_vexpand(stack, TRUE);
    gtk_box_append(GTK_BOX(root), stack);
    gtk_stack_add_titled(GTK_STACK(stack), panel_options(s), "panel", "Panel");
    s->editor = gtk_text_view_new();
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(s->editor), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(s->editor), GTK_WRAP_WORD_CHAR);
    g_autofree char *source = NULL;
    if (g_file_get_contents(panel_get_profile_file(), &source, NULL, NULL) &&
        g_utf8_validate(source, -1, NULL)) {
        s->lines = g_strsplit(source, "\n", -1);
        for (int i = 0; s->lines[i]; i++) {
            g_autofree char *line = g_strdup(s->lines[i]);
            if (equal(g_strstrip(line), "}")) {
                s->global_end = i;
                g_autofree char *plugins = g_strjoinv("\n", s->lines + i + 1);
                gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(s->editor)), plugins, -1);
                break;
            }
        }
    }
    gtk_stack_add_titled(GTK_STACK(stack), scrolled(s->editor), "plugins", "Plugins");
    GtkWidget *path = gtk_label_new(panel_get_profile_file());
    gtk_label_set_selectable(GTK_LABEL(path), TRUE);
    gtk_label_set_wrap(GTK_LABEL(path), TRUE);
    gtk_stack_add_titled(GTK_STACK(stack), path, "profile", "Profile");
    s->error = gtk_label_new("");
    gtk_label_set_wrap(GTK_LABEL(s->error), TRUE);
    gtk_box_append(GTK_BOX(root), s->error);
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, BUTTON_GAP);
    gtk_widget_set_halign(row, GTK_ALIGN_END);
    GtkWidget *save = gtk_button_new_with_label("Save and reload");
    GtkWidget *close = gtk_button_new_with_label("Cancel");
    if (!s->global_end) {
        gtk_label_set_text(GTK_LABEL(s->error), "Cannot read profile. Check the Global block and UTF-8 encoding.");
        gtk_widget_set_sensitive(save, FALSE);
    }
    gtk_widget_add_css_class(save, "suggested-action");
    g_signal_connect(close, "clicked", G_CALLBACK(cancel), s);
    g_signal_connect(save, "clicked", G_CALLBACK(apply), s);
    gtk_box_append(GTK_BOX(row), close);
    gtk_box_append(GTK_BOX(row), save);
    gtk_box_append(GTK_BOX(root), row);
    gtk_window_present(GTK_WINDOW(window));
}
