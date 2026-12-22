/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */

/* Clawd's show on panels of every shape: every pixel is drawn, he is there
 * when he should be, the panel is empty at the start of each round, and nothing
 * is written past an edge, which the build with the sanitizers sees. */
#include "../src/clawd/show.h"

#include <stdio.h>
#include <stdlib.h>

#define NOT_DRAWN 0xffffffffu
#define BODY 0xd77757u

static int failed;

/* How many pixels are his body's. */
static int his(uint32_t *pixels, int width, int height, long long ms) {
  int count = 0;
  for (int i = 0; i < width * height; i++)
    pixels[i] = NOT_DRAWN;
  show_draw(pixels, width, height, ms);
  for (int i = 0; i < width * height; i++) {
    if (pixels[i] == NOT_DRAWN) {
      fprintf(stderr, "%dx%d at %lld ms: a pixel is not drawn\n", width, height,
              ms);
      failed = 1;
      return 0;
    }
    count += pixels[i] == BODY;
  }
  return count;
}

/* From his run's end to the next, and from his walk to the kitchen on. */
static int in_the_middle(int ms) {
  return (ms >= 2500 && ms <= 11920) || (ms >= 16300 && ms <= 28680);
}

int main(void) {
  static const int sizes[][2] = {{108, 234}, {234, 108}, {151, 151}, {45, 400},
                                 {400, 41},  {30, 30},   {1, 1}};
  for (size_t i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++) {
    const int width = sizes[i][0], height = sizes[i][1];
    /* its own memory, so a write past the end is seen */
    uint32_t *pixels = malloc((size_t)width * (size_t)height * 4);
    if (!pixels)
      return 1;
    const int cell = width / 44 < height / 40 ? width / 44 : height / 40;
    for (int ms = 0; ms < 60000; ms += 10) {
      const int count = his(pixels, width, height, ms), now = ms % 30000;
      /* In the kitchen he is the smallest, and more than 100 cells. */
      if ((now == 0 && count) ||
          (in_the_middle(now) && count < 100 * cell * cell)) {
        fprintf(stderr, "%dx%d at %d ms: %d pixels of him\n", width, height, ms,
                count);
        failed = 1;
      }
    }
    free(pixels);
  }
  return failed;
}
