/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Zygone's own settings, drawn above the guest and touched before it. A guest
 * that turned or scaled itself may have broken its own touch: this still
 * works. Each button asks for a setting as a line in the control pipe would. */
#include "menu.h"

#include "../clawd/splash.h"
#include "../include/control.h"
#include "internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define BUTTON 0x262626u
#define LABEL 0xf2f2f2u
#define NOTE 0x8a8a8au
#define HANDLE 0xbdbdbdu
#define HANDLE_ALPHA 140 /* of 255 */

static void hide(struct panel *panel) { panel->menu(panel, NULL, 0, 0, 0, 0); }

static void draw_handle(struct panel *panel) {
  const double u = menu_u(panel->width, panel->height);
  const int thick = (int)ceil(MENU_HANDLE_THICK * u),
            long_ = (int)ceil(MENU_HANDLE_LONG * u);
  /* Drawn lying, as the pill is, and stood up. */
  uint32_t *lying = calloc((size_t)thick * (size_t)long_, 4),
           *standing = calloc((size_t)thick * (size_t)long_, 4);
  if (lying && standing) {
    splash_pill(lying, long_, thick, long_ / 2.0, thick / 2.0, long_, thick,
                0xffffffu);
    for (int y = 0; y < long_; y++)
      for (int x = 0; x < thick; x++) {
        const uint32_t a =
            (lying[(size_t)x * (size_t)long_ + (size_t)y] & 0xff) *
            HANDLE_ALPHA / 255;
        const uint32_t v = a * (HANDLE & 0xff) / 255; /* premultiplied */
        standing[(size_t)y * (size_t)thick + (size_t)x] =
            a << 24 | v << 16 | v << 8 | v;
      }
    panel->menu(panel, standing, thick, long_, (int)(MENU_HANDLE_INSET * u),
                (panel->height - long_) / 2);
  }
  free(lying);
  free(standing);
}

static const char *label(const struct server *server, int row) {
  static const char *const labels[MENU_ROWS] = {
      [MENU_TURN_LEFT] = "Turn left",   [MENU_TURN_RIGHT] = "Turn right",
      [MENU_LARGER] = "Larger",         [MENU_SMALLER] = "Smaller",
      [MENU_FASTER] = "Mouse faster",   [MENU_SLOWER] = "Mouse slower",
      [MENU_LEAVE] = "Back to Android", [MENU_CLOSE] = "Close"};
  if (row == MENU_TOUCHPAD)
    return server->pad.on ? "Touchpad: on" : "Touchpad: off";
  return labels[row];
}

/* Opaque, in the splash's black and greys: grey has no order of colours to
 * get wrong, and nothing of the guest shows through to confuse a finger. */
static void draw_sheet(struct server *server) {
  struct panel *panel = server->panel;
  const int w = panel->width, h = panel->height;
  const double u = menu_u(w, h), wide = menu_button_width(w, h);
  uint32_t *pixels = calloc((size_t)w * (size_t)h, 4);
  if (!pixels)
    return;
  const double title = menu_row_y(w, h, -1);
  splash_text(pixels, w, h, w / 2.0, title - 8 * u, 24 * u, wide, LABEL,
              "Zygone");
  char status[64];
  snprintf(status, sizeof(status), "Turned %d, at %d%%, mouse %d%%",
           panel->turn, panel->zoom, (int)lround(server->pointer.speed * 100));
  splash_text(pixels, w, h, w / 2.0, title + 16 * u, 12 * u, wide, NOTE,
              status);
  for (int row = 0; row < MENU_ROWS; row++) {
    const double y = menu_row_y(w, h, row);
    splash_pill(pixels, w, h, w / 2.0, y, wide, 44 * u, BUTTON);
    splash_text(pixels, w, h, w / 2.0, y, 15 * u, wide - 24 * u, LABEL,
                label(server, row));
  }
  for (size_t i = 0; i < (size_t)w * (size_t)h; i++)
    pixels[i] |= 0xff000000u;
  panel->menu(panel, pixels, w, h, 0, 0);
  free(pixels);
}

void menu_draw(struct server *server) {
  struct panel *panel = server->panel;
  if (!panel->menu)
    return;
  if (!server->shown)
    hide(panel);
  else if (server->menu.open)
    draw_sheet(server);
  else
    draw_handle(panel);
}

bool menu_wants(struct server *server, double x, double y) {
  const struct panel *panel = server->panel;
  if (!panel->menu || !server->shown ||
      (!server->menu.open &&
       !menu_on_handle(panel->width, panel->height, x, y)))
    return false;
  server->menu.press_x = x;
  server->menu.press_y = y;
  return true;
}

static int row_at(const struct panel *panel, double x, double y) {
  const int w = panel->width, h = panel->height;
  const double u = menu_u(w, h);
  if (fabs(x - w / 2.0) > menu_button_width(w, h) / 2)
    return -1;
  for (int row = 0; row < MENU_ROWS; row++)
    if (fabs(y - menu_row_y(w, h, row)) < 22 * u)
      return row;
  return -1;
}

static void ask(struct server *server, int kind, int value) {
  if (server->events.setting)
    server->events.setting(server->events.data, kind, value);
}

/* After the touch packet: a setting changed at once, as on the fake panel,
 * would otherwise lift fingers in the middle of reading them. */
static void act(void *data) {
  struct server *server = data;
  const struct panel *panel = server->panel;
  const int row = server->menu.row;
  const int mouse = (int)lround(server->pointer.speed * 100);
  switch (row) {
  case MENU_TURN_LEFT:
    ask(server, CONTROL_TURN, (panel->turn + 270) % 360);
    break;
  case MENU_TURN_RIGHT:
    ask(server, CONTROL_TURN, (panel->turn + 90) % 360);
    break;
  case MENU_LARGER:
    if (panel->zoom + 25 <= ZOOM_MOST)
      ask(server, CONTROL_ZOOM, panel->zoom + 25);
    break;
  case MENU_SMALLER:
    if (panel->zoom - 25 >= ZOOM_LEAST)
      ask(server, CONTROL_ZOOM, panel->zoom - 25);
    break;
  case MENU_TOUCHPAD:
    ask(server, CONTROL_TOUCHPAD, !server->pad.on);
    break;
  case MENU_FASTER:
    ask(server, CONTROL_MOUSE,
        mouse * 5 / 4 > MOUSE_MOST ? MOUSE_MOST : mouse * 5 / 4);
    break;
  case MENU_SLOWER:
    ask(server, CONTROL_MOUSE,
        mouse * 4 / 5 < MOUSE_LEAST ? MOUSE_LEAST : mouse * 4 / 5);
    break;
  case MENU_LEAVE:
    if (server->events.leave)
      server->events.leave(server->events.data);
    break;
  case MENU_CLOSE:
    server->menu.open = false;
    menu_draw(server);
    break;
  }
}

/* What a setting changes comes back through server_resized() and the others,
 * and they draw the menu again. */
void menu_finger(struct server *server, bool down, double x, double y) {
  const struct panel *panel = server->panel;
  if (down)
    return;
  /* It went down on the handle: a tap, or a swipe out of the edge as Samsung's
   * own edge panel opens, wherever it lifts. */
  if (!server->menu.open) {
    server->menu.open = true;
    menu_draw(server);
    return;
  }
  const int pressed = row_at(panel, server->menu.press_x, server->menu.press_y),
            lifted = row_at(panel, x, y);
  if (pressed < 0 && lifted < 0) { /* beside the buttons: done */
    server->menu.open = false;
    menu_draw(server);
  } else if (pressed == lifted) {
    server->menu.row = pressed;
    wl_event_loop_add_idle(server->loop, act, server);
  }
}
