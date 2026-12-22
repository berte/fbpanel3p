#ifndef FBPANEL_GENMON_FORMAT_H
#define FBPANEL_GENMON_FORMAT_H

#include <pango/pango.h>

/* Only one string argument is passed to g_markup_printf_escaped(). */
static gboolean genmon_valid_format(const char *fmt)
{
    gboolean seen = FALSE;

    for (const char *p = fmt; *p; p++) {
        if (*p != '%')
            continue;
        p++;
        if (*p == 's' && !seen)
            seen = TRUE;
        else if (*p != '%')
            return FALSE;
    }
    return seen;
}

static char *genmon_markup(const char *fmt, const char *size,
                           const char *color, const char *text)
{
    if (fmt && genmon_valid_format(fmt)) {
        char *markup = g_markup_printf_escaped(fmt, text);
        if (markup && pango_parse_markup(markup, -1, 0, NULL, NULL, NULL, NULL))
            return markup;
        g_free(markup);
    }
    return g_markup_printf_escaped("<span size='%s' foreground='%s'>%s</span>",
                                   size, color, text);
}

#endif
