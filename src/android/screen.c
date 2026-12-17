/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "zygone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* "Physical size: 1440x3040\nOverride size: 1080x2280": the last one is what
 * Android draws at. The display hardware scales it to the panel. */
static const char *last_number(const char *text) {
  const char *colon = strrchr(text, ':');
  return colon ? colon + 1 : "";
}

/* shortcut: the size is for a phone held upright, handle rotation before
 * supporting others */
bool screen_read(struct screen_info *screen) {
  char out[256], period[64];
  int density = 0;
  memset(screen, 0, sizeof(*screen));
  if (RUN(out, sizeof(out), "wm", "size") != 0 ||
      sscanf(last_number(out), "%dx%d", &screen->width, &screen->height) != 2 ||
      screen->width < 1 || screen->height < 1) {
    fprintf(
        stderr,
        "cannot read the screen's size from 'wm size'. Is Android running?\n");
    return false;
  }
  /* The first line is the time of one refresh in ns. */
  const long long ns =
      RUN(period, sizeof(period), "dumpsys", "SurfaceFlinger", "--latency") == 0
          ? atoll(period)
          : 0;
  screen->hz = ns > 0 ? (int)((1000000000LL + ns / 2) / ns) : 60;
  if (RUN(out, sizeof(out), "sh", "-c",
          "dumpsys display | grep -m 1 -o 'DisplayCutout{insets=Rect([0-9]*, "
          "[0-9]*'") == 0)
    sscanf(out, "DisplayCutout{insets=Rect(%*d, %d", &screen->top);
  if (screen->top < 0 || screen->top > screen->height / 4)
    screen->top = 0;
  if (RUN(out, sizeof(out), "wm", "density") == 0)
    density = atoi(last_number(out));
  if (density < 1)
    density = 160;
  /* From the density Android uses, so that a desktop picks the same scale. */
  screen->width_mm = screen->width * 254 / (density * 10);
  screen->height_mm = screen->height * 254 / (density * 10);
  return true;
}
