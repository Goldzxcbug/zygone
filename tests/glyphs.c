/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */

/* The menu's "90" and degree sign at any size: below 48 pixels, the small
 * masks have no degree sign, and it came out as "90?". */
#include "../src/clawd/splash.h"

#include <stdio.h>
#include <string.h>

static unsigned long drawn(const char *line, double size) {
  static uint32_t pixels[200 * 120];
  memset(pixels, 0, sizeof(pixels));
  splash_text(pixels, 200, 120, 100, 60, size, 190, 0xffffff, line);
  unsigned long sum = 0;
  for (size_t i = 0; i < sizeof(pixels) / sizeof(pixels[0]); i++)
    sum = sum * 31 + (pixels[i] & 0xff);
  return sum;
}

int main(void) {
  int failed = 0;
  for (double size = 20; size <= 80; size += 10)
    if (drawn("90\xb0", size) == drawn("90?", size)) {
      fprintf(stderr, "the degree sign is a '?' at %.0f pixels\n", size);
      failed = 1;
    }
  return failed;
}
