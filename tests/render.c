/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What render() is asked to draw again, it draws: no pixel of a larger picture
 * keeps what was in it before. A window with a smaller surface on top, and the
 * damage is just that one, at every zoom. */
#include "../src/server/internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#define OLD 0x01020304u /* no surface here has it */
#define SIDE 60

void server_log(const char *format, ...) {
  va_list args;
  va_start(args, format);
  vfprintf(stderr, format, args);
  va_end(args);
  fputc('\n', stderr);
}

/* A single pixel, stretched. */
static void shape(struct surface *surface, struct server *server,
                  struct buffer *buffer, uint32_t pixel, int side) {
  *buffer = (struct buffer){.pixel = pixel,
                            .fence = -1,
                            .opaque = pixel >> 24 == 0xff,
                            .width = 1,
                            .height = 1};
  surface->server = server;
  surface->current.buffer = buffer;
  surface->current.scale = 1;
  surface->current.view = NO_VIEW;
  surface->current.view.to_width = surface->current.view.to_height = side;
  wl_list_init(&surface->above);
  wl_list_init(&surface->below);
}

int main(void) {
  static uint32_t pixels[SIDE * 3 * SIDE * 3];
  int wrong = 0;
  for (int zoom = 101; zoom <= 300; zoom++)
    for (int at = 1; at < SIDE / 2; at++) {
      struct panel panel = {.width = SIDE, .height = SIDE, .density = zoom};
      struct server server = {.panel = &panel};
      struct buffer buffers[2];
      struct surface window = {0}, top = {0};
      wl_list_init(&server.toplevels);
      wl_list_init(&server.popups);
      shape(&window, &server, &buffers[0], 0xff0000ffu, SIDE);
      shape(&top, &server, &buffers[1], 0xff00ff00u, SIDE / 3);
      struct xdg_surface xdg = {.server = &server, .surface = &window};
      struct subsurface sub = {
          .surface = &top, .parent = &window, .x = at, .y = at};
      window.xdg = &xdg;
      top.sub = &sub;
      wl_list_insert(&server.toplevels, &xdg.link);
      wl_list_insert(&window.above, &sub.link);
      const int side = panel_pixels(SIDE, zoom);
      for (int i = 0; i < side * side; i++)
        pixels[i] = OLD;
      const struct rect damage = {at, at, at + SIDE / 3, at + SIDE / 3},
                        in = picture_rect(&panel, damage);
      render(&server, pixels, side, damage);
      for (int y = in.y1; y < in.y2; y++)
        for (int x = in.x1; x < in.x2; x++)
          wrong += pixels[y * side + x] == OLD;
    }
  if (wrong)
    printf("FAILED: %d pixels were not drawn\n", wrong);
  return wrong != 0;
}
