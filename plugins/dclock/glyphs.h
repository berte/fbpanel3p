/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_CLOCK_GLYPHS_H
#define FBPANEL_CLOCK_GLYPHS_H

/* dclock_glyphs.png stores digits 0 through 9, then the colon. */
#define GLYPH_STRIDE 20
#define COLON_INDEX 10
#define COLON_WIDTH 7
#define DIGIT_WIDTH 11
#define DIGIT_HEIGHT 15
#define CLOCK_PAIR_WIDTH (2 * DIGIT_WIDTH)

static inline int clock_line_width(int fields)
{
    return fields * CLOCK_PAIR_WIDTH + (fields - 1) * COLON_WIDTH;
}

#endif
