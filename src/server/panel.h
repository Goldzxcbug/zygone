/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_PANEL_H
#define ZG_PANEL_H

#include <stdbool.h>
#include <stdint.h>

struct rect {
  int x1, y1, x2, y2; /* x2 and y2 are outside */
};

/* Where the picture goes: a SurfaceFlinger layer on a phone, a file in the
 * tests. */
struct panel {
  int width, height, hz;
  int top; /* lines above the picture that the camera hides. The touchscreen
            * covers them. */
  int width_mm, height_mm;
  /* Returns the pixels, RGBA in memory order. Everything inside *damage must be
   * drawn again, and *damage may have grown. stride is in pixels. NULL when the
   * panel is gone. */
  uint32_t *(*lock)(struct panel *panel, struct rect *damage, int *stride);
  void (*post)(struct panel *panel);
};

#endif
