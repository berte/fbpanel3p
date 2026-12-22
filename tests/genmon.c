/* SPDX-License-Identifier: GPL-2.0-only */

#include "../plugins/genmon/format.h"

static void
check(const char *format, const char *expected)
{
    g_autofree char *markup = genmon_markup(format, "small", "blue", "A&B <C>");
    g_assert_cmpstr(markup, ==, expected);
}

int main(void)
{
    const char *fallback = "<span size='small' foreground='blue'>A&amp;B &lt;C&gt;</span>";

    check("<b>%s</b> %%", "<b>A&amp;B &lt;C&gt;</b> %");
    check(NULL, fallback);
    check("", fallback);
    check("%%s", fallback);
    check("%s %s", fallback);
    check("%d", fallback);
    check("%s%", fallback);
    check("<b>%s", fallback);
    return 0;
}
