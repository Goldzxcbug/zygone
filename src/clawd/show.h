/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_SHOW_H
#define ZG_SHOW_H

#include <stdint.h>

/* Clawd's show, ms after its start, 30 seconds and then again: he runs in,
 * dances, plays football, cooks, and ends it with a rave. Every pixel is drawn,
 * XRGB, width to a line. */
void show_draw(uint32_t *pixels, int width, int height, long long ms);

#endif
