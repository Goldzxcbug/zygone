/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_SPLASH_H
#define ZG_SPLASH_H

#include <stdint.h>

/* What the panel shows while a booted guest starts: pitch black, the name, a
 * bar of the time that is left, which guest, and the way back. pixels are
 * XRGB, width to a line. */

/* Everything but the bar. */
void splash_still(uint32_t *pixels, int width, int height, const char *guest);
/* The bar, with left (1 to 0) of the time. Says which lines it drew. */
void splash_bar(uint32_t *pixels, int width, int height, double left, int *y,
                int *lines);

#endif
