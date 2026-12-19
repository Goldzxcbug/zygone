/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Zygone's own settings, as a monitor's menu: a floating button that a finger
 * can move, and a card next to it with a tab for each setting. They are drawn
 * above the guest and touched before it, so they still work when a desktop has
 * turned or scaled itself and broken its own touch. A key asks for a setting
 * as a line in the control pipe would, and the change comes back through
 * server_resized() and the others, which draw the menu again. */
#include "menu.h"

#include "../include/control.h"
#include "draw.h"
#include "internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define IDLE_MS 4000 /* untouched this long, the button fades */
#define IDLE_FADE 0.45

/* The splash's greys. */
#define INK 0xf2f2f2u
#define KEY 0x262626u
#define LABEL 0xa8a8a8u
#define FILL 0xbdbdbdu

/* What a finger went down on. */
enum target {
  NOTHING, /* beside the card: closes it */
  BUTTON,
  TAB, /* + enum menu_tab */
  LEFT = TAB + MENU_TABS,
  RIGHT,
  TOUCHSCREEN,
  TOUCHPAD,
  LEAVE,
};

enum glyph {
  PLUS,
  MINUS,
  TURN_LEFT,
  TURN_RIGHT,
  ROTATE,
  ZOOM,
  POINTER,
  ANDROID,
};

/* A glyph drawn on a 24 by 24 grid, the box's top left at x, y. ground is the
 * colour under it, for holes. */
static void glyph(const struct canvas *c, enum glyph which, double x, double y,
                  double box, uint32_t ink, uint32_t ground) {
  const double s = box / 24;
#define LINE(x0, y0, x1, y1, w)                                                \
  draw_segment(c, x + (x0) * s, y + (y0) * s, x + (x1) * s, y + (y1) * s,      \
               (w) * s, ink)
#define DEG (M_PI / 180)
  switch (which) {
  case PLUS:
    LINE(12, 5, 12, 19, 2);
    /* fall through */
  case MINUS:
    LINE(5, 12, 19, 12, 2);
    break;
  case TURN_RIGHT: /* most of a circle, and its head */
    draw_arc(c, x + 12 * s, y + 12 * s, 7 * s, -45 * DEG, 315 * DEG, 2 * s,
             ink);
    LINE(14, 5, 10.5, 1.5, 2);
    LINE(14, 5, 10.5, 8.5, 2);
    break;
  case TURN_LEFT: /* the same, mirrored */
    draw_arc(c, x + 12 * s, y + 12 * s, 7 * s, -90 * DEG, 315 * DEG, 2 * s,
             ink);
    LINE(10, 5, 13.5, 1.5, 2);
    LINE(10, 5, 13.5, 8.5, 2);
    break;
  case ROTATE: /* a phone, and an arrow round it */
    draw_arc(c, x + 12 * s, y + 12 * s, 8 * s, -30 * DEG, 300 * DEG, 1.75 * s,
             ink);
    LINE(14, 4, 11, 1, 1.75);
    LINE(14, 4, 11, 7, 1.75);
    draw_round_frame(c, x + 8.25 * s, y + 6.75 * s, 7.5 * s, 10.5 * s, 2.25 * s,
                     1.5 * s, ink);
    break;
  case ZOOM: /* a magnifier with a plus */
    draw_ring(c, x + 10.5 * s, y + 10.5 * s, 6.5 * s, 1.75 * s, ink);
    LINE(15.5, 15.5, 20, 20, 1.75);
    LINE(8, 10.5, 13, 10.5, 1.75);
    LINE(10.5, 8, 10.5, 13, 1.75);
    break;
  case POINTER: /* the arrow a mouse moves */
    LINE(7, 4, 7, 19, 1.75);
    LINE(7, 19, 11, 15, 1.75);
    LINE(11, 15, 17, 15, 1.75);
    LINE(17, 15, 7, 4, 1.75);
    break;
  case ANDROID:
    /* The Android robot is reproduced or modified from work created and shared
     * by Google and used according to terms described in the Creative Commons
     * 3.0 Attribution License. Its head: a half disc, two eyes cut out of it,
     * two antennae. */
    draw_half_disc(c, x + 12 * s, y + 17.5 * s, 9 * s, ink);
    draw_circle(c, x + 8.6 * s, y + 14.1 * s, 1.15 * s, ground);
    draw_circle(c, x + 15.4 * s, y + 14.1 * s, 1.15 * s, ground);
    LINE(7.4, 10.7, 5.1, 7.4, 1.5);
    LINE(16.6, 10.7, 18.9, 7.4, 1.5);
    break;
  }
#undef LINE
#undef DEG
}

static double u_of(const struct panel *panel) {
  return menu_u(panel->width, panel->height);
}

/* The button's middle, where it was put or where a finger drags it. */
static void button_middle(const struct server *server, double *x, double *y) {
  const struct panel *panel = server->panel;
  if (server->menu.dragging) {
    *x = server->menu.x;
    *y = server->menu.y;
    return;
  }
  menu_button_at(panel->width, panel->height, !server->menu.left,
                 server->menu.placed ? server->menu.place : MENU_PLACE, x, y);
}

static void card_corner(const struct server *server, double *x, double *y) {
  double bx, by;
  button_middle(server, &bx, &by);
  menu_card_at(server->panel->width, server->panel->height, bx, by, x, y);
}

static int button_size(const struct panel *panel) {
  return (int)ceil(MENU_BUTTON * u_of(panel));
}

/* Puts the button's layer with its middle at x, y. pixels NULL only moves it.
 */
static void put_button(struct panel *panel, const uint32_t *pixels, double x,
                       double y) {
  const int size = button_size(panel);
  panel->button(panel, pixels, size, size, (int)lround(x - size / 2.0),
                (int)lround(y - size / 2.0));
}

static void draw_button(struct server *server) {
  struct panel *panel = server->panel;
  const double u = u_of(panel);
  const int size = button_size(panel);
  struct canvas c = {calloc((size_t)size * (size_t)size, 4), size, size};
  if (!c.pixels)
    return;
  const bool held = server->menu.target == BUTTON, open = server->menu.open;
  const double fade = server->menu.idle && !held && !open ? IDLE_FADE : 1;
  const uint32_t edge = open   ? draw_colour(INK, 1)
                        : held ? draw_colour(INK, 0.40)
                               : draw_colour(INK, 0.22 * fade),
                 body = open   ? draw_colour(INK, 1)
                        : held ? draw_colour(KEY, 0.92)
                               : draw_colour(0x111111u, 0.78 * fade),
                 mark = open ? draw_colour(0, 1) : draw_colour(INK, fade);
  draw_round_frame(&c, 0, 0, MENU_BUTTON * u, MENU_BUTTON * u, 12 * u, u, edge);
  draw_round_rect(&c, u, u, (MENU_BUTTON - 2) * u, (MENU_BUTTON - 2) * u,
                  11 * u, body);
  /* Zygone's Z, in one stroke. */
  draw_segment(&c, 13 * u, 14 * u, 27 * u, 14 * u, 2.5 * u, mark);
  draw_segment(&c, 27 * u, 14 * u, 13 * u, 26 * u, 2.5 * u, mark);
  draw_segment(&c, 13 * u, 26 * u, 27 * u, 26 * u, 2.5 * u, mark);
  double x, y;
  button_middle(server, &x, &y);
  put_button(panel, c.pixels, x, y);
  free(c.pixels);
}

/* A round key, d across, its middle at x, y in the card. */
static void key(const struct canvas *c, double u, double x, double y, double d,
                enum glyph which, double box, bool pressed, bool off) {
  const uint32_t ground = pressed ? draw_colour(INK, 1)
                          : off   ? draw_colour(KEY, 0.40)
                                  : draw_colour(KEY, 1);
  draw_circle(c, x * u, y * u, d / 2 * u, ground);
  glyph(c, which, (x - box / 2) * u, (y - box / 2) * u, box * u,
        pressed ? draw_colour(0, 1)
        : off   ? draw_colour(INK, 0.25)
                : draw_colour(INK, 1),
        ground);
}

/* A bar of the value, long wide from x in the card, at y, part of it filled. */
static void bar(const struct canvas *c, double u, double x, double y,
                double long_, double part) {
  part = part < 0 ? 0 : part > 1 ? 1 : part;
  draw_round_rect(c, x * u, (y - 1.5) * u, long_ * u, 3 * u, 1.5 * u,
                  draw_colour(KEY, 1));
  if (part > 0)
    draw_round_rect(c, x * u, (y - 1.5) * u, long_ * part * u, 3 * u, 1.5 * u,
                    draw_colour(FILL, 1));
}

static int mouse_percent(const struct server *server) {
  return (int)lround(server->pointer.speed * 100);
}

static void draw_card(struct server *server) {
  struct panel *panel = server->panel;
  const double u = u_of(panel);
  const int w = (int)ceil(MENU_CARD_W * u), h = (int)ceil(MENU_CARD_H * u);
  struct canvas c = {calloc((size_t)w * (size_t)h, 4), w, h};
  if (!c.pixels)
    return;
  const int target = server->menu.target, tab = server->menu.tab;
  const uint32_t ink = draw_colour(INK, 1), label = draw_colour(LABEL, 1);
  draw_round_rect(&c, 0, 0, MENU_CARD_W * u, MENU_CARD_H * u, 22 * u,
                  draw_colour(0, 0.88));
  draw_round_frame(&c, 0, 0, MENU_CARD_W * u, MENU_CARD_H * u, 22 * u, u,
                   draw_colour(INK, 0.12));

  static const char *const names[MENU_TABS] = {"Rotate", "Zoom", "Pointer",
                                               "Android"};
  static const enum glyph marks[MENU_TABS] = {ROTATE, ZOOM, POINTER, ANDROID};
  for (int i = 0; i < MENU_TABS; i++) {
    const bool lit = i == tab || target == TAB + i;
    const double x = menu_tab_x(i);
    const uint32_t ground = draw_colour(lit ? INK : KEY, 1);
    draw_round_rect(&c, x * u, MENU_TAB_Y * u, MENU_TAB_W * u, MENU_TAB_H * u,
                    14 * u, ground);
    glyph(&c, marks[i], (x + 24.5) * u, (MENU_TAB_Y + 9) * u, 22 * u,
          draw_colour(lit ? 0 : INK, 1), ground);
    draw_text(&c, (x + 35.5) * u, (MENU_TAB_Y + 44) * u, 11 * u, 68 * u,
              draw_colour(lit ? KEY : LABEL, 1), names[i]);
  }

  /* The stage, in its own coordinates from its top left. */
  const double sx = MENU_STAGE_X, sy = MENU_STAGE_Y;
  char value[32];
  if (tab == MENU_ROTATE) {
    key(&c, u, sx + MENU_KEY_LEFT, sy + MENU_KEY_Y, MENU_KEY_D, TURN_LEFT, 30,
        target == LEFT, false);
    key(&c, u, sx + MENU_KEY_RIGHT, sy + MENU_KEY_Y, MENU_KEY_D, TURN_RIGHT, 30,
        target == RIGHT, false);
    draw_text(&c, (sx + 154) * u, (sy + 30) * u, 12 * u, 140 * u, label,
              "Rotate");
    snprintf(value, sizeof(value), "%d\xb0", panel->turn);
    draw_text(&c, (sx + 154) * u, (sy + 64) * u, 40 * u, 140 * u, ink, value);
  } else if (tab == MENU_ZOOM) {
    key(&c, u, sx + MENU_KEY_LEFT, sy + MENU_KEY_Y, MENU_KEY_D, MINUS, 30,
        target == LEFT, panel->zoom - 25 < ZOOM_LEAST);
    key(&c, u, sx + MENU_KEY_RIGHT, sy + MENU_KEY_Y, MENU_KEY_D, PLUS, 30,
        target == RIGHT, panel->zoom + 25 > ZOOM_MOST);
    draw_text(&c, (sx + 154) * u, (sy + 30) * u, 12 * u, 140 * u, label,
              "Zoom");
    snprintf(value, sizeof(value), "%d%%", panel->zoom);
    draw_text(&c, (sx + 154) * u, (sy + 64) * u, 40 * u, 140 * u, ink, value);
    bar(&c, u, sx + 94, sy + 95, 120,
        (panel->zoom - ZOOM_LEAST) / (double)(ZOOM_MOST - ZOOM_LEAST));
  } else if (tab == MENU_POINTER) {
    const bool pad = server->pad.on;
    const int speed = mouse_percent(server);
    draw_round_rect(&c, (sx + 22) * u, (sy + 4) * u, 264 * u, 44 * u, 22 * u,
                    draw_colour(KEY, 1));
    for (int i = 0; i < 2; i++) {
      const bool on = i == pad, pressed = target == TOUCHSCREEN + i;
      const double mx = sx + (i ? 218 : 90);
      if (on || pressed)
        draw_round_rect(&c, (mx - 64) * u, (sy + 8) * u, 128 * u, 36 * u,
                        18 * u, draw_colour(INK, on ? 1 : 0.6));
      draw_text(&c, mx * u, (sy + 26) * u, 14 * u, 120 * u,
                draw_colour(on || pressed ? 0 : INK, 1),
                i ? "Touchpad" : "Touchscreen");
    }
    key(&c, u, sx + 30, sy + 84, 44, MINUS, 24, target == LEFT,
        speed * 4 / 5 < MOUSE_LEAST);
    key(&c, u, sx + 278, sy + 84, 44, PLUS, 24, target == RIGHT,
        speed * 5 / 4 > MOUSE_MOST);
    draw_text(&c, (sx + 154) * u, (sy + 67) * u, 11 * u, 140 * u, label,
              pad ? "Touchpad speed" : "Mouse speed");
    snprintf(value, sizeof(value), "%d%%", speed);
    draw_text(&c, (sx + 154) * u, (sy + 86) * u, 20 * u, 140 * u, ink, value);
    bar(&c, u, sx + 82, sy + 106, 144,
        log(speed / (double)MOUSE_LEAST) /
            log(MOUSE_MOST / (double)MOUSE_LEAST));
  } else {
    const bool pressed = target == LEAVE;
    const uint32_t ground = draw_colour(pressed ? INK : KEY, 1),
                   on = draw_colour(pressed ? 0 : INK, 1);
    draw_round_rect(&c, (sx + 34) * u, (sy + 27) * u, 240 * u, 64 * u, 32 * u,
                    ground);
    glyph(&c, ANDROID, (sx + 71) * u, (sy + 44) * u, 30 * u, on, ground);
    draw_text(&c, (sx + 175) * u, (sy + 59) * u, 17 * u, 130 * u, on,
              "Back to Android");
  }
  double x, y;
  card_corner(server, &x, &y);
  panel->menu(panel, c.pixels, w, h, (int)lround(x), (int)lround(y));
  free(c.pixels);
}

static int idle(void *data) {
  struct server *server = data;
  server->menu.idle = true;
  if (server->shown && !server->menu.open && server->panel->button)
    draw_button(server);
  return 0;
}

/* Touched: the button is seen whole, and fades again later. */
static void awake(struct server *server) {
  const bool was = server->menu.idle;
  server->menu.idle = false;
  if (!server->menu.idle_timer)
    server->menu.idle_timer =
        wl_event_loop_add_timer(server->loop, idle, server);
  if (server->menu.idle_timer)
    wl_event_source_timer_update(server->menu.idle_timer, IDLE_MS);
  if (was && server->shown)
    draw_button(server);
}

void menu_draw(struct server *server) {
  struct panel *panel = server->panel;
  if (!panel->menu || !panel->button)
    return;
  if (!server->shown) {
    panel->menu(panel, NULL, 0, 0, 0, 0);
    panel->button(panel, NULL, 0, 0, 0, 0);
    return;
  }
  if (!server->menu.idle_timer)
    awake(server);
  if (server->menu.open)
    draw_card(server);
  else
    panel->menu(panel, NULL, 0, 0, 0, 0);
  draw_button(server);
}

void menu_destroy(struct server *server) {
  if (server->menu.idle_timer)
    wl_event_source_remove(server->menu.idle_timer);
  server->menu.idle_timer = NULL;
}

void server_menu_place(struct server *server, int place) {
  if (place < 0 || place >= 2000)
    return;
  server->menu.left = place < 1000;
  server->menu.place = place % 1000;
  server->menu.placed = true;
  menu_draw(server);
}

/* What is under x, y on the card: NOTHING beside it, -1 on it but on nothing
 * that does something. */
static int card_target(const struct server *server, double x, double y) {
  const double u = u_of(server->panel);
  double cx, cy;
  card_corner(server, &cx, &cy);
  x = (x - cx) / u;
  y = (y - cy) / u;
  if (x < 0 || y < 0 || x > MENU_CARD_W || y > MENU_CARD_H)
    return NOTHING;
  if (y >= MENU_TAB_Y && y <= MENU_TAB_Y + MENU_TAB_H)
    for (int i = 0; i < MENU_TABS; i++)
      if (x >= menu_tab_x(i) && x <= menu_tab_x(i) + MENU_TAB_W)
        return TAB + i;
  /* In the stage. A key takes a finger a little outside its circle. */
  x -= MENU_STAGE_X;
  y -= MENU_STAGE_Y;
  const int tab = server->menu.tab;
  if (tab == MENU_ROTATE || tab == MENU_ZOOM) {
    const double r = MENU_KEY_D / 2 + 4;
    if (hypot(x - MENU_KEY_LEFT, y - MENU_KEY_Y) <= r)
      return LEFT;
    if (hypot(x - MENU_KEY_RIGHT, y - MENU_KEY_Y) <= r)
      return RIGHT;
  } else if (tab == MENU_POINTER) {
    if (y >= 4 && y <= 48 && x >= 22 && x <= 286)
      return x < 154 ? TOUCHSCREEN : TOUCHPAD;
    if (hypot(x - 30, y - 84) <= 26)
      return LEFT;
    if (hypot(x - 278, y - 84) <= 26)
      return RIGHT;
  } else if (x >= 34 && x <= 274 && y >= 27 && y <= 91) {
    return LEAVE;
  }
  return -1;
}

bool menu_wants(struct server *server, double x, double y) {
  const struct panel *panel = server->panel;
  if (!panel->menu || !panel->button || !server->shown)
    return false;
  const double reach = MENU_BUTTON_REACH * u_of(panel);
  double bx, by;
  button_middle(server, &bx, &by);
  int target;
  if (fabs(x - bx) <= reach && fabs(y - by) <= reach)
    target = BUTTON;
  else if (server->menu.open)
    target = card_target(server, x, y);
  else
    return false;
  server->menu.target = target;
  server->menu.press_x = x;
  server->menu.press_y = y;
  awake(server);
  menu_draw(server); /* pressed */
  return true;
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
  const int tab = server->menu.tab, action = server->menu.action;
  const int speed = mouse_percent(server);
  if (action == LEAVE) {
    if (server->events.leave)
      server->events.leave(server->events.data);
  } else if (action == TOUCHSCREEN || action == TOUCHPAD) {
    if (server->pad.on != (action == TOUCHPAD))
      ask(server, CONTROL_TOUCHPAD, action == TOUCHPAD);
  } else if (tab == MENU_ROTATE) {
    ask(server, CONTROL_TURN,
        (panel->turn + (action == LEFT ? 270 : 90)) % 360);
  } else if (tab == MENU_ZOOM) {
    const int zoom = panel->zoom + (action == LEFT ? -25 : 25);
    if (zoom >= ZOOM_LEAST && zoom <= ZOOM_MOST)
      ask(server, CONTROL_ZOOM, zoom);
  } else if (tab == MENU_POINTER) {
    const int next = action == LEFT ? speed * 4 / 5 : speed * 5 / 4;
    if (next >= MOUSE_LEAST && next <= MOUSE_MOST && next != speed)
      ask(server, CONTROL_MOUSE, next);
  }
}

/* The button follows a finger that pushed it past MENU_DRAG, and goes to the
 * nearer side when it lifts. A finger that did not push it that far tapped. */
static void button_finger(struct server *server, bool down, double x,
                          double y) {
  struct panel *panel = server->panel;
  const double u = u_of(panel);
  const double dx = x - server->menu.press_x, dy = y - server->menu.press_y;
  if (down && !server->menu.dragging && hypot(dx, dy) > MENU_DRAG * u) {
    double bx, by;
    button_middle(server, &bx, &by);
    server->menu.x = bx;
    server->menu.y = by;
    server->menu.dragging = true;
    if (server->menu.open) { /* a drag puts the card away */
      server->menu.open = false;
      panel->menu(panel, NULL, 0, 0, 0, 0);
      draw_button(server);
    }
  }
  if (!server->menu.dragging) {
    if (!down) { /* a tap: the card opens, or closes */
      server->menu.open = !server->menu.open;
      server->menu.target = NOTHING;
      menu_draw(server);
    }
    return;
  }
  const double near = (MENU_EDGE + MENU_BUTTON / 2) * u;
  const double bx = fmin(fmax(server->menu.x + dx, near), panel->width - near),
               by = fmin(fmax(server->menu.y + dy, near), panel->height - near);
  if (down) { /* only moved: SurfaceFlinger moves the layer, nothing is drawn */
    put_button(panel, NULL, bx, by);
    return;
  }
  server->menu.dragging = false;
  server->menu.target = NOTHING;
  server->menu.left = bx < panel->width / 2.0;
  server->menu.place =
      (int)lround((by - near) / (panel->height - 2 * near) * 999);
  server->menu.placed = true;
  ask(server, CONTROL_BUTTON,
      server->menu.place + (server->menu.left ? 0 : 1000));
  menu_draw(server);
}

void menu_finger(struct server *server, bool down, double x, double y) {
  const int target = server->menu.target;
  awake(server);
  if (target == BUTTON) {
    button_finger(server, down, x, y);
    return;
  }
  if (down)
    return;
  const int lifted = card_target(server, x, y);
  server->menu.target = NOTHING;
  if (target == NOTHING && lifted == NOTHING) { /* beside it: done */
    server->menu.open = false;
    menu_draw(server);
    return;
  }
  if (target >= TAB && target < TAB + MENU_TABS && target == lifted) {
    server->menu.tab = target - TAB; /* drawn once, on its new tab */
    menu_draw(server);
    return;
  }
  menu_draw(server); /* no longer pressed */
  if (target > BUTTON && target == lifted) {
    server->menu.action = target;
    wl_event_loop_add_idle(server->loop, act, server);
  }
}
