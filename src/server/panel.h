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
  uint64_t gpu; /* device number of the render node, 0 if there is none */
  /* Returns the pixels, RGBA in memory order. Everything inside *damage must be
   * drawn again, and *damage may have grown. stride is in pixels. NULL when the
   * panel is gone. */
  uint32_t *(*lock)(struct panel *panel, struct rect *damage, int *stride);
  void (*post)(struct panel *panel);

  /* The rest is for GPU pictures, and NULL where the panel cannot do it. */
  /* Waits until the GPU is done with all that it was given so far. */
  void (*wait_gpu)(struct panel *panel);
  /* Makes a dma-buf of BGRX pixels something that show() takes. NULL if this
   * phone refuses it. whole: the picture starts where the memory does. */
  void *(*adopt)(struct panel *panel, int fd, bool whole, int width, int height,
                 int stride);
  void (*forget)(struct panel *panel, void *picture);
  /* Puts it above what lock() draws, once the GPU is done with it. NULL takes
   * it away. For each call that worked, released_fd gives one byte when the
   * picture before that one is not read any more. */
  bool (*show)(struct panel *panel, void *picture, int x, int y, int width,
               int height);
  int released_fd;
  /* Above show()'s picture. pixels are premultiplied RGBA without padding, or
   * NULL for the same as before. No width means no cursor. */
  void (*cursor)(struct panel *panel, const uint32_t *pixels, int width,
                 int height, int x, int y);
};

#endif
