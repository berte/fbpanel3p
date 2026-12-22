/* SPDX-License-Identifier: GPL-2.0-only */

#ifndef FBPANEL_STRUT_H
#define FBPANEL_STRUT_H

/* EWMH stores the four offsets first, then a start/end pair per edge. */
enum { STRUT_LEFT, STRUT_RIGHT, STRUT_TOP, STRUT_BOTTOM, STRUT_EDGES };
#define STRUT_START(edge) (STRUT_EDGES + 2 * (edge))
#define STRUT_END(edge) (STRUT_START(edge) + 1)
#define STRUT_FIELDS (STRUT_EDGES + 2 * STRUT_EDGES)

#endif
