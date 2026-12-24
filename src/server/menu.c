/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Zygone's own settings, as a monitor's menu: a handle on the glass's side
 * that a finger taps or swipes in from, and a card beside it with a tab for
 * each setting. They are drawn above the guest and touched before it, so they
 * still work when a desktop has turned or scaled itself and broken its own
 * touch. A key asks for a setting as a line in the control pipe would, and the
 * change comes back through server_resized() and the others, which draw the
 * menu again. */
#include "menu.h"

#include "../include/control.h"
#include "draw.h"
#include "internal.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDLE_MS 4000 /* untouched this long, the handle fades */
#define IDLE_FADE 0.45

/* The splash's greys. */
#define INK 0xf2f2f2u
#define KEY 0x262626u
#define LABEL 0xa8a8a8u
#define FILL 0xbdbdbdu

/* What a finger went down on. */
enum target {
  NOTHING, /* beside the card: closes it */
  HANDLE,
  TAB, /* + enum menu_tab */
  LEFT = TAB + MENU_TABS,
  RIGHT,
  TOUCHSCREEN,
  TOUCHPAD,
  LEAVE,
  DIMMER, /* More's list */
  BRIGHTER,
  CUTOUT,
  KEYBOARD_ROW,
  SCROLL, /* a finger that went down on the list and moved: it scrolls */
};

/* What a finger on the handle is doing. */
enum phase {
  PRESSED, /* down, and not yet anything else */
  ARMED,   /* held still: the handle can be moved */
  MOVING,
  DONE, /* opened, or let go of: the rest of the touch does nothing */
};

enum glyph {
  PLUS,
  MINUS,
  TURN_LEFT,
  TURN_RIGHT,
  ROTATE,
  ZOOM,
  TOUCH,
  SPEED,
  SCREEN, /* a phone with a finger on it */
  PAD,    /* a laptop's touchpad */
  ANDROID,
  SLIDERS, /* More */
  SUN,
  NOTCH,    /* a phone with its camera's notch */
  KEYBOARD, /* a keyboard's outline, its keys and space */
};

/* A glyph drawn on a 24 by 24 grid, the box's top left at x, y. ground is the
 * colour under it, for holes. */
static void glyph(const struct canvas *c, enum glyph which, double x, double y,
                  double box, uint32_t ink, uint32_t ground) {
  const double s = box / 24;
#define LINE(x0, y0, x1, y1, w)                                                \
  draw_segment(c, x + (x0) * s, y + (y0) * s, x + (x1) * s, y + (y1) * s,      \
               (w) * s, ink)
#define ARC(cx, cy, r, start, sweep, w)                                        \
  draw_arc(c, x + (cx) * s, y + (cy) * s, (r) * s, (start) * DEG,              \
           (sweep) * DEG, (w) * s, ink)
/* A rounded rectangle's line, centred on x0..x1, y0..y1. */
#define OUTLINE(x0, y0, x1, y1, r, w)                                          \
  draw_round_frame(c, x + ((x0) - (w) / 2) * s, y + ((y0) - (w) / 2) * s,      \
                   ((x1) - (x0) + (w)) * s, ((y1) - (y0) + (w)) * s,           \
                   ((r) + (w) / 2) * s, (w) * s, ink)
#define DEG (M_PI / 180)
  switch (which) {
  case PLUS:
    LINE(12, 5, 12, 19, 2);
    /* fall through */
  case MINUS:
    LINE(5, 12, 19, 12, 2);
    break;
  case TURN_RIGHT: /* most of a circle, and its head */
    ARC(12, 12, 7, -45, 315, 2);
    LINE(14, 5, 10.5, 1.5, 2);
    LINE(14, 5, 10.5, 8.5, 2);
    break;
  case TURN_LEFT: /* the same, mirrored */
    ARC(12, 12, 7, -90, 315, 2);
    LINE(10, 5, 13.5, 1.5, 2);
    LINE(10, 5, 13.5, 8.5, 2);
    break;
  case ROTATE: /* a phone, and an arrow round it */
    ARC(12, 12, 8, -30, 300, 1.75);
    LINE(14, 4, 11, 1, 1.75);
    LINE(14, 4, 11, 7, 1.75);
    OUTLINE(9, 7.5, 15, 16.5, 1.5, 1.5);
    break;
  case ZOOM: /* a magnifier with a plus */
    draw_ring(c, x + 10.5 * s, y + 10.5 * s, 6.5 * s, 1.75 * s, ink);
    LINE(15.5, 15.5, 20, 20, 1.75);
    LINE(8, 10.5, 13, 10.5, 1.75);
    LINE(10.5, 8, 10.5, 13, 1.75);
    break;
  case TOUCH: /* a fingertip, and two ripples */
    LINE(9, 22, 9, 13, 1.75);
    LINE(15, 22, 15, 13, 1.75);
    ARC(12, 13, 3, 180, 180, 1.75);
    ARC(12, 13, 6.5, -150, 120, 1.75);
    ARC(12, 13, 10, -140, 100, 1.75);
    break;
  case SPEED: /* a gauge */
    ARC(12, 14, 8, 150, 240, 1.75);
    LINE(12, 14, 16.5, 9.5, 1.75);
    draw_circle(c, x + 12 * s, y + 14 * s, 1.75 * s, ink);
    break;
  case SCREEN:
    OUTLINE(3, 2, 15, 20, 2.5, 1.75);
    /* The phone's corner under the finger is hidden in the ground's colour. */
    draw_segment(c, x + 14.5 * s, y + 23.5 * s, x + 14.5 * s, y + 13 * s,
                 8.5 * s, ground);
    LINE(12, 23, 12, 13, 1.75);
    LINE(17, 23, 17, 13, 1.75);
    ARC(14.5, 13, 2.5, 180, 180, 1.75);
    ARC(14.5, 11.2, 5, -160, 140, 1.75);
    break;
  case PAD:
    OUTLINE(3, 5, 21, 19, 2.5, 1.75);
    LINE(3, 15, 21, 15, 1.75);
    LINE(12, 15, 12, 19, 1.75);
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
  case SLIDERS:
    LINE(4, 8, 20, 8, 1.75);
    LINE(4, 16, 20, 16, 1.75);
    draw_circle(c, x + 15 * s, y + 8 * s, 3 * s, ink);
    draw_circle(c, x + 9 * s, y + 16 * s, 3 * s, ink);
    break;
  case SUN:
    draw_ring(c, x + 12 * s, y + 12 * s, 3.5 * s, 1.75 * s, ink);
    for (int i = 0; i < 8; i++) { /* rays from 6 to 8.5 out, every 45 degrees */
      const double a = i * 45 * DEG, dx = cos(a), dy = sin(a);
      LINE(12 + 6 * dx, 12 + 6 * dy, 12 + 8.5 * dx, 12 + 8.5 * dy, 1.75);
    }
    break;
  case NOTCH:
    OUTLINE(6, 2, 18, 22, 3, 1.75);
    draw_round_rect(c, x + 9.5 * s, y + 2 * s, 5 * s, 3 * s, 1.5 * s, ink);
    break;
  case KEYBOARD:
    OUTLINE(2, 6, 22, 18, 2.5, 1.75);
    for (int i = 0; i < 4; i++)
      draw_circle(c, x + (6 + 4 * i) * s, y + 10 * s, s, ink);
    LINE(8, 14, 16, 14, 2);
    break;
  }
#undef LINE
#undef ARC
#undef OUTLINE
#undef DEG
}

static double u_of(const struct panel *panel) {
  return menu_u(panel->width, panel->height);
}

/* The glass's pixels to the panel's one: the menu is drawn at that. */
static double density(const struct panel *panel) {
  return (panel->zoom > 0 ? panel->zoom : 100) / 100.0;
}

/* The handle's middle, where it was put. */
static void handle_middle(const struct server *server, double *x, double *y) {
  const struct panel *panel = server->panel;
  menu_button_at(panel->width, panel->height, osk_height(server),
                 !server->menu.left,
                 server->menu.placed ? server->menu.place : MENU_PLACE, x, y);
}

static void card_corner(const struct server *server, double *x, double *y) {
  double bx, by;
  handle_middle(server, &bx, &by);
  menu_card_at(server->panel->width, server->panel->height, bx, by, x, y);
}

/* The handle's layer. Moving it only moves the layer: pixels NULL. While a
 * finger moves it, it is centred on x, y; else it lies on its side. */
static void put_handle(struct server *server, const uint32_t *pixels,
                       bool moving, double x, double y) {
  struct panel *panel = server->panel;
  const double u = u_of(panel), k = density(panel);
  const double w = MENU_LAYER_W * u, h = MENU_LAYER_H * u;
  const double left = moving              ? x - w / 2
                      : server->menu.left ? 0
                                          : panel->width - w;
  /* The size as draw_handle() has it: h * k is a row more at a zoom of 90. */
  panel->button(panel, pixels, (int)ceil(MENU_LAYER_W * (u * k)),
                (int)ceil(MENU_LAYER_H * (u * k)), (int)lround(left),
                (int)lround(y - h / 2), k);
}

/* A bar with round ends, wide by tall, its outer side at d from the layer's
 * side that lies on the glass's edge. */
static void bar(const struct canvas *c, const struct server *server, double u,
                double d, double wide, double tall, uint32_t colour) {
  const double x = server->menu.left ? d : MENU_LAYER_W - d - wide;
  draw_round_rect(c, x * u, (MENU_LAYER_H - tall) / 2 * u, wide * u, tall * u,
                  wide / 2 * u, colour);
}

static void draw_handle(struct server *server) {
  struct panel *panel = server->panel;
  const double u = u_of(panel) * density(panel); /* in the glass's pixels */
  const int w = (int)ceil(MENU_LAYER_W * u), h = (int)ceil(MENU_LAYER_H * u);
  struct canvas c = {calloc((size_t)w * (size_t)h, 4), w, h};
  if (!c.pixels)
    return;
  const bool on = server->menu.target == HANDLE;
  const int phase = server->menu.phase;
  if (on && (phase == ARMED || phase == MOVING)) { /* the grip */
    const double gx = (MENU_LAYER_W - 16) / 2.0, gy = (MENU_LAYER_H - 72) / 2.0;
    draw_round_rect(&c, gx * u, gy * u, 16 * u, 72 * u, 8 * u,
                    draw_colour(KEY, 0.92));
    draw_round_frame(&c, gx * u, gy * u, 16 * u, 72 * u, 8 * u, u,
                     draw_colour(INK, 0.40));
    for (int i = -1; i <= 1; i++)
      draw_segment(&c, 5 * u, (MENU_LAYER_H / 2 + 6 * i) * u, 11 * u,
                   (MENU_LAYER_H / 2 + 6 * i) * u, 1.5 * u,
                   draw_colour(INK, 1));
  } else if (on && phase == PRESSED) { /* grown past the finger */
    bar(&c, server, u, 3, 10, 80, draw_colour(KEY, 0.92));
    bar(&c, server, u, 6.5, 3, 68, draw_colour(INK, 1));
  } else if (server->menu.open) {
    bar(&c, server, u, MENU_BAR_D, MENU_BAR_W, MENU_BAR_H, draw_colour(INK, 1));
    bar(&c, server, u, 6, 2, 52, draw_colour(0, 1));
  } else {
    const double fade = server->menu.idle ? IDLE_FADE : 1;
    bar(&c, server, u, MENU_BAR_D, MENU_BAR_W, MENU_BAR_H,
        draw_colour(0x111111u, 0.55 * fade));
    bar(&c, server, u, 6, 2, 52, draw_colour(INK, 0.85 * fade));
  }
  if (on && phase == MOVING) {
    put_handle(server, c.pixels, true,
               server->menu.last_x + server->menu.grab_x,
               server->menu.last_y + server->menu.grab_y);
  } else {
    double x, y;
    handle_middle(server, &x, &y);
    put_handle(server, c.pixels, false, x, y);
  }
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
static void value_bar(const struct canvas *c, double u, double x, double y,
                      double long_, double part) {
  part = part < 0 ? 0 : part > 1 ? 1 : part;
  draw_round_rect(c, x * u, (y - 1.5) * u, long_ * u, 3 * u, 1.5 * u,
                  draw_colour(KEY, 1));
  if (part > 0)
    draw_round_rect(c, x * u, (y - 1.5) * u, long_ * part * u, 3 * u, 1.5 * u,
                    draw_colour(FILL, 1));
}

/* One line of text, its left end at x and its middle at y, in u. */
static void text_from(const struct canvas *c, double u, double x, double y,
                      double size, double room, uint32_t colour,
                      const char *line) {
  const double wide = fmin(draw_text_width(size * u, line), room * u);
  draw_text(c, x * u + wide / 2, y * u, size * u, room * u, colour, line);
}

static bool has_camera(const struct panel *panel) { return panel->camera > 0; }
static bool under_camera(const struct panel *panel) {
  return has_camera(panel) && panel->top == 0;
}

/* The brightness keys' next values: steps of 10, on the tens. */
static int brighter(int percent) {
  return percent / 10 * 10 + 10 > 100 ? 100 : percent / 10 * 10 + 10;
}
static int dimmer(int percent) {
  const int next = (percent + 9) / 10 * 10 - 10;
  return next < MENU_BRIGHTNESS_LEAST ? MENU_BRIGHTNESS_LEAST : next;
}

/* A row of More's with a switch, its top at t: on or off, or greyed out when
 * the phone cannot do it. A finger on the row shows on all of it. */
static void switch_row(const struct canvas *c, double u, double t, bool pressed,
                       enum glyph which, const char *name, bool can, bool on) {
  if (pressed)
    draw_round_rect(c, 0, t * u, MENU_LIST_W * u, MENU_ROW_H * u, 10 * u,
                    draw_colour(KEY, 0.60));
  glyph(c, which, 12 * u, (t + 14) * u, 20 * u, draw_colour(LABEL, 1),
        draw_colour(0, 0.88));
  text_from(c, u, 44, t + 24, 14, 200, draw_colour(can ? INK : LABEL, 1), name);
  draw_round_rect(c, 256 * u, (t + 12) * u, 40 * u, 24 * u, 12 * u,
                  !can ? draw_colour(KEY, 0.40)
                  : on ? draw_colour(INK, 1)
                       : draw_colour(KEY, 1));
  draw_circle(c, (on ? 284 : 268) * u, (t + 24) * u, 9 * u,
              !can ? draw_colour(INK, 0.25)
              : on ? draw_colour(0, 1)
                   : draw_colour(LABEL, 1));
}

/* More's rows, in a picture of their own from the first row's top left, which
 * the card shows through its window from scroll down. Each row: an icon, its
 * name, and a small control at its right. */
static void more_stage(const struct canvas *c, const struct server *server,
                       double u, int target) {
  const struct panel *panel = server->panel;
  const double l = 0, w = MENU_LIST_W, rh = MENU_ROW_H;
  const uint32_t divider = draw_colour(INK, 0.12), sheet = draw_colour(0, 0.88);
  draw_round_rect(c, l * u, 0, w * u, u, 0, divider);
  for (int i = 1; i < MENU_ROWS; i++)
    draw_round_rect(c, (l + 44) * u, rh * i * u, 252 * u, u, 0, divider);

  double t = 0; /* the row's top */
  const bool pressed = target == LEAVE;
  glyph(c, ANDROID, (l + 12) * u, (t + 14) * u, 20 * u, draw_colour(LABEL, 1),
        sheet);
  text_from(c, u, l + 44, t + 24, 14, 130, draw_colour(INK, 1), "Android");
  if (pressed)
    draw_round_rect(c, (l + 224) * u, (t + 10) * u, 72 * u, 28 * u, 14 * u,
                    draw_colour(INK, 1));
  draw_round_frame(c, (l + 224) * u, (t + 10) * u, 72 * u, 28 * u, 14 * u, u,
                   draw_colour(INK, pressed ? 1 : 0.40));
  draw_text(c, (l + 260) * u, (t + 24) * u, 12 * u, 60 * u,
            draw_colour(pressed ? 0 : INK, 1), "Return");

  t += rh;
  switch_row(c, u, t, target == KEYBOARD_ROW, KEYBOARD, "Keyboard", true,
             server->osk.shown);

  t += rh;
  const bool camera = has_camera(panel);
  switch_row(c, u, t, target == CUTOUT, NOTCH,
             camera ? "Use the camera area" : "No camera cutout", camera,
             under_camera(panel));

  t += rh;
  const int percent = server->menu.brightness;
  char value[16];
  snprintf(value, sizeof(value), percent > 0 ? "%d%%" : "-", percent);
  glyph(c, SUN, (l + 12) * u, (t + 14) * u, 20 * u, draw_colour(LABEL, 1),
        sheet);
  text_from(c, u, l + 44, t + 24, 14, 130, draw_colour(INK, 1), "Brightness");
  key(c, u, l + MENU_DIMMER_X, t + 24, 28, MINUS, 14, target == DIMMER,
      percent <= MENU_BRIGHTNESS_LEAST);
  draw_text(c, (l + 238) * u, (t + 24) * u, 14 * u, 40 * u, draw_colour(INK, 1),
            value);
  key(c, u, l + MENU_BRIGHTER_X, t + 24, 28, PLUS, 14, target == BRIGHTER,
      percent <= 0 || percent >= 100);
}

static int mouse_percent(const struct server *server) {
  return (int)lround(server->pointer.speed * 100);
}

/* The stage of a tab with two round keys, a caption and a value. */
static void keys_stage(const struct canvas *c, double u, int target,
                       enum glyph less, enum glyph more, bool less_off,
                       bool more_off, const char *caption, const char *value) {
  const double sx = MENU_STAGE_X, sy = MENU_STAGE_Y;
  key(c, u, sx + MENU_KEY_LEFT, sy + MENU_KEY_Y, MENU_KEY_D, less, 30,
      target == LEFT, less_off);
  key(c, u, sx + MENU_KEY_RIGHT, sy + MENU_KEY_Y, MENU_KEY_D, more, 30,
      target == RIGHT, more_off);
  draw_text(c, (sx + 154) * u, (sy + 30) * u, 12 * u, 140 * u,
            draw_colour(LABEL, 1), caption);
  draw_text(c, (sx + 154) * u, (sy + 64) * u, 40 * u, 140 * u,
            draw_colour(INK, 1), value);
}

static void forget_more(struct server *server) {
  free(server->menu.card.pixels);
  free(server->menu.list.pixels);
  server->menu.card = server->menu.list = (struct canvas){0};
}

/* More's list through the card's window, from scroll down, and its bar. */
static void list_window(const struct server *server, const struct canvas *c,
                        double u) {
  draw_picture(c, &server->menu.list, (int)lround(MENU_LIST_X * u),
               (int)lround(MENU_LIST_Y * u),
               (int)lround(server->menu.scroll * u),
               (int)lround(MENU_LIST_H * u));
  if (MENU_LIST_MOST > 0) {
    const double most = MENU_LIST_MOST, all = MENU_ROWS * MENU_ROW_H,
                 length = fmax(24, MENU_LIST_H * MENU_LIST_H / all);
    draw_round_rect(
        c, MENU_SCROLL_X * u,
        (MENU_LIST_Y + (MENU_LIST_H - length) * server->menu.scroll / most) * u,
        3 * u, length * u, 1.5 * u, draw_colour(INK, 0.30));
  }
}

/* Hands the card's picture to its layer, and frees it. */
static void show_card(struct server *server, struct canvas *c) {
  struct panel *panel = server->panel;
  double x, y;
  card_corner(server, &x, &y);
  panel->menu(panel, c->pixels, c->width, c->height, (int)lround(x),
              (int)lround(y), density(panel));
  free(c->pixels);
}

static void draw_card(struct server *server) {
  struct panel *panel = server->panel;
  const double u = u_of(panel) * density(panel); /* in the glass's pixels */
  const int w = (int)ceil(MENU_CARD_W * u), h = (int)ceil(MENU_CARD_H * u);
  forget_more(server);
  struct canvas c = {calloc((size_t)w * (size_t)h, 4), w, h};
  if (!c.pixels)
    return;
  const int target = server->menu.target, tab = server->menu.tab;
  draw_round_rect(&c, 0, 0, MENU_CARD_W * u, MENU_CARD_H * u, 22 * u,
                  draw_colour(0, 0.88));
  draw_round_frame(&c, 0, 0, MENU_CARD_W * u, MENU_CARD_H * u, 22 * u, u,
                   draw_colour(INK, 0.12));

  static const char *const names[MENU_TABS] = {"Rotate", "Zoom", "Touch",
                                               "Speed", "More"};
  static const enum glyph marks[MENU_TABS] = {ROTATE, ZOOM, TOUCH, SPEED,
                                              SLIDERS};
  for (int i = 0; i < MENU_TABS; i++) {
    const bool lit = i == tab || target == TAB + i;
    const double x = menu_tab_x(i);
    const uint32_t ground = draw_colour(lit ? INK : KEY, 1);
    draw_round_rect(&c, x * u, MENU_TAB_Y * u, MENU_TAB_W * u, MENU_TAB_H * u,
                    14 * u, ground);
    glyph(&c, marks[i], (x + 17) * u, (MENU_TAB_Y + 9) * u, 22 * u,
          draw_colour(lit ? 0 : INK, 1), ground);
    draw_text(&c, (x + 28) * u, (MENU_TAB_Y + 44) * u, 11 * u, 52 * u,
              draw_colour(lit ? KEY : LABEL, 1), names[i]);
  }

  /* The stage, in its own coordinates from its top left. */
  const double sx = MENU_STAGE_X, sy = MENU_STAGE_Y;
  char value[32];
  if (tab == MENU_ROTATE) {
    snprintf(value, sizeof(value), "%d\xb0", panel->turn);
    keys_stage(&c, u, target, TURN_LEFT, TURN_RIGHT, false, false, "Rotate",
               value);
  } else if (tab == MENU_ZOOM) {
    snprintf(value, sizeof(value), "%d%%", panel->zoom);
    keys_stage(&c, u, target, MINUS, PLUS, panel->zoom - 25 < ZOOM_LEAST,
               panel->zoom + 25 > ZOOM_MOST, "Zoom", value);
    value_bar(&c, u, sx + 94, sy + 95, 120,
              (panel->zoom - ZOOM_LEAST) / (double)(ZOOM_MOST - ZOOM_LEAST));
  } else if (tab == MENU_SPEED) {
    const int speed = mouse_percent(server);
    snprintf(value, sizeof(value), "%d%%", speed);
    keys_stage(&c, u, target, MINUS, PLUS, speed * 4 / 5 < MOUSE_LEAST,
               speed * 5 / 4 > MOUSE_MOST,
               server->pad.on ? "Touchpad speed" : "Mouse speed", value);
    value_bar(&c, u, sx + 94, sy + 95, 120,
              log(speed / (double)MOUSE_LEAST) /
                  log(MOUSE_MOST / (double)MOUSE_LEAST));
  } else if (tab == MENU_TOUCH) {
    static const char *const tile_names[2] = {"Touchscreen", "Touchpad"},
                             *const hints[2] = {"Tap what you see",
                                                "Move a pointer"};
    for (int i = 0; i < 2; i++) {
      const bool chosen = i == server->pad.on,
                 pressed = target == TOUCHSCREEN + i && !chosen;
      const double tx = sx + (i ? 158 : 4), ty = sy + 15;
      const uint32_t ground = draw_colour(chosen    ? INK
                                          : pressed ? 0x8c8c8cu
                                                    : KEY,
                                          1);
      const uint32_t ink = draw_colour(chosen || pressed ? 0 : INK, 1);
      draw_round_rect(&c, tx * u, ty * u, 146 * u, 88 * u, 18 * u, ground);
      glyph(&c, i ? PAD : SCREEN, (tx + 59) * u, (ty + 13) * u, 28 * u, ink,
            ground);
      draw_text(&c, (tx + 73) * u, (ty + 56) * u, 15 * u, 130 * u, ink,
                tile_names[i]);
      draw_text(&c, (tx + 73) * u, (ty + 74) * u, 11 * u, 130 * u,
                draw_colour(chosen || pressed ? KEY : LABEL, 1), hints[i]);
    }
  } else {
    struct canvas list = {NULL, (int)ceil(MENU_LIST_W * u),
                          (int)ceil(MENU_ROWS * MENU_ROW_H * u)};
    list.pixels = calloc((size_t)list.width * (size_t)list.height, 4);
    struct canvas card = {malloc((size_t)w * (size_t)h * 4), w, h};
    if (list.pixels && card.pixels) {
      more_stage(&list, server, u, target);
      memcpy(card.pixels, c.pixels, (size_t)w * (size_t)h * 4);
      server->menu.list = list;
      server->menu.card = card;
      list_window(server, &c, u);
    } else {
      free(list.pixels);
      free(card.pixels);
    }
  }
  show_card(server, &c);
}

/* A scroll step: the card kept by the last whole draw, with the list laid on
 * it again from the new scroll. */
static void scrolled(void *data) {
  struct server *server = data;
  struct panel *panel = server->panel;
  server->menu.scroll_queued = false;
  if (!panel->menu || !server->shown || !server->menu.open ||
      server->menu.tab != MENU_MORE)
    return;
  const double u = u_of(panel) * density(panel);
  const struct canvas *kept = &server->menu.card;
  const size_t size = (size_t)kept->width * (size_t)kept->height * 4;
  struct canvas c = {NULL, kept->width, kept->height};
  if (!kept->pixels || kept->width != (int)ceil(MENU_CARD_W * u) ||
      kept->height != (int)ceil(MENU_CARD_H * u) ||
      !(c.pixels = malloc(size))) {
    draw_card(server);
    return;
  }
  memcpy(c.pixels, kept->pixels, size);
  list_window(server, &c, u);
  show_card(server, &c);
}

static int idle(void *data) {
  struct server *server = data;
  server->menu.idle = true;
  if (server->shown && !server->menu.open && server->panel->button)
    draw_handle(server);
  return 0;
}

/* Touched: the handle is seen whole, and fades again later. */
static void awake(struct server *server) {
  const bool was = server->menu.idle;
  server->menu.idle = false;
  if (!server->menu.idle_timer)
    server->menu.idle_timer =
        wl_event_loop_add_timer(server->loop, idle, server);
  if (server->menu.idle_timer)
    wl_event_source_timer_update(server->menu.idle_timer, IDLE_MS);
  if (was && server->shown)
    draw_handle(server);
}

void menu_draw(struct server *server) {
  struct panel *panel = server->panel;
  if (!panel->menu || !panel->button)
    return;
  if (!server->shown) {
    panel->menu(panel, NULL, 0, 0, 0, 0, 1);
    panel->button(panel, NULL, 0, 0, 0, 0, 1);
    return;
  }
  if (!server->menu.idle_timer)
    awake(server);
  if (server->menu.open)
    draw_card(server);
  else {
    forget_more(server);
    panel->menu(panel, NULL, 0, 0, 0, 0, 1);
  }
  draw_handle(server);
}

void menu_destroy(struct server *server) {
  if (server->menu.idle_timer)
    wl_event_source_remove(server->menu.idle_timer);
  if (server->menu.hold_timer)
    wl_event_source_remove(server->menu.hold_timer);
  server->menu.idle_timer = server->menu.hold_timer = NULL;
  forget_more(server);
}

void server_brightness(struct server *server, int percent) {
  if (percent < 1 || percent > 100 || percent == server->menu.brightness)
    return;
  server->menu.brightness = percent;
  if (server->menu.open)
    menu_draw(server);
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
  if (tab == MENU_ROTATE || tab == MENU_ZOOM || tab == MENU_SPEED) {
    const double r = MENU_KEY_D / 2.0 + 4;
    if (hypot(x - MENU_KEY_LEFT, y - MENU_KEY_Y) <= r)
      return LEFT;
    if (hypot(x - MENU_KEY_RIGHT, y - MENU_KEY_Y) <= r)
      return RIGHT;
  } else if (tab == MENU_TOUCH) {
    if (y >= 15 && y <= 103 && x >= 4 && x <= 150)
      return TOUCHSCREEN;
    if (y >= 15 && y <= 103 && x >= 158 && x <= 304)
      return TOUCHPAD;
  } else {
    /* More's list, in row coordinates. The keys and Return take the row's
     * height, the switches the whole row. */
    x += MENU_STAGE_X - MENU_LIST_X;
    y += MENU_STAGE_Y - MENU_LIST_Y;
    if (x < 0 || x > MENU_LIST_W || y < 0 || y > MENU_LIST_H)
      return -1;
    const int row = (int)((y + server->menu.scroll) / MENU_ROW_H);
    const int percent = server->menu.brightness;
    if (row == 0 && x >= 216 && x <= 304)
      return LEAVE;
    if (row == 1)
      return KEYBOARD_ROW;
    if (row == 2 && has_camera(server->panel))
      return CUTOUT;
    if (row == 3 && fabs(x - MENU_DIMMER_X) <= 22 &&
        percent > MENU_BRIGHTNESS_LEAST)
      return DIMMER;
    if (row == 3 && fabs(x - MENU_BRIGHTER_X) <= 22 && percent > 0 &&
        percent < 100)
      return BRIGHTER;
  }
  return -1;
}

/* Held still long enough: the handle can be moved. */
static int hold(void *data) {
  struct server *server = data;
  if (server->menu.target == HANDLE && server->menu.phase == PRESSED) {
    double bx, by;
    handle_middle(server, &bx, &by);
    server->menu.phase = ARMED;
    server->menu.press_x = server->menu.last_x;
    server->menu.press_y = server->menu.last_y;
    server->menu.grab_x = bx - server->menu.last_x;
    server->menu.grab_y = by - server->menu.last_y;
    draw_handle(server);
  }
  return 0;
}

bool menu_at(const struct server *server, double x, double y) {
  const struct panel *panel = server->panel;
  if (!panel->menu || !panel->button || !server->shown)
    return false;
  double bx, by;
  handle_middle(server, &bx, &by);
  return server->menu.open || /* the card, and all else closes it */
         menu_on_handle(panel->width, panel->height, bx, by, x, y);
}

bool menu_wants(struct server *server, double x, double y) {
  if (!menu_at(server, x, y))
    return false;
  const int target = server->menu.open ? card_target(server, x, y) : HANDLE;
  server->menu.target = target;
  server->menu.phase = PRESSED;
  server->menu.scroll0 = server->menu.scroll;
  server->menu.press_x = server->menu.last_x = x;
  server->menu.press_y = server->menu.last_y = y;
  if (target == HANDLE) {
    if (!server->menu.hold_timer)
      server->menu.hold_timer =
          wl_event_loop_add_timer(server->loop, hold, server);
    if (server->menu.hold_timer)
      wl_event_source_timer_update(server->menu.hold_timer, MENU_HOLD_MS);
  }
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
  const int tab = server->menu.action_tab, action = server->menu.action;
  const int speed = mouse_percent(server);
  server->menu.actions--;
  if (action == LEAVE) {
    if (server->events.leave)
      server->events.leave(server->events.data);
  } else if (action == DIMMER || action == BRIGHTER) {
    const int now = server->menu.brightness;
    ask(server, CONTROL_BRIGHTNESS,
        action == DIMMER ? dimmer(now) : brighter(now));
  } else if (action == KEYBOARD_ROW) { /* then it is typed on: the card goes */
    server->menu.open = false;
    osk_show(server, !server->osk.shown);
    menu_draw(server);
  } else if (action == CUTOUT) {
    ask(server, CONTROL_CUTOUT, !under_camera(panel));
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
  } else if (tab == MENU_SPEED) {
    const int next = action == LEFT ? speed * 4 / 5 : speed * 5 / 4;
    if (next >= MOUSE_LEAST && next <= MOUSE_MOST && next != speed)
      ask(server, CONTROL_MOUSE, next);
  }
}

static void stop_hold(struct server *server) {
  if (server->menu.hold_timer)
    wl_event_source_timer_update(server->menu.hold_timer, 0);
}

/* A finger that went down on the handle: a tap or an inward swipe opens the
 * card, a finger held still can move it, anything else is let go of. */
void menu_cancel(struct server *server) {
  stop_hold(server);
  server->menu.phase = DONE;
  server->menu.target = NOTHING;
  menu_draw(server);
}

static void handle_finger(struct server *server, bool down, double x,
                          double y) {
  struct panel *panel = server->panel;
  const double u = u_of(panel);
  const double dx = x - server->menu.press_x, dy = y - server->menu.press_y;
  const bool moved = hypot(dx, dy) > MENU_SLOP * u;
  const double in = server->menu.left ? dx : -dx; /* toward the middle */
  switch (server->menu.phase) {
  case PRESSED:
    if (!down || (in >= MENU_SWIPE * u && in >= 1.5 * fabs(dy))) {
      stop_hold(server);
      server->menu.phase = DONE;
      server->menu.open = !down ? !moved : true; /* a tap, or a swipe */
      server->menu.scroll = 0;
      menu_draw(server);
    } else if (moved) { /* along the edge, or out: not for us */
      stop_hold(server);
      server->menu.phase = DONE;
      draw_handle(server);
    }
    break;
  case ARMED:
    if (moved) {
      server->menu.phase = MOVING;
      draw_handle(server);
    } else if (!down) { /* held, and let go: a palm on the edge */
      server->menu.phase = DONE;
    }
    break;
  case MOVING: {
    const double e = MENU_EDGE * u;
    double top, bottom;
    menu_handle_range(panel->width, panel->height, osk_height(server), &top,
                      &bottom);
    const double gx = fmin(fmax(x + server->menu.grab_x, e + 8 * u),
                           panel->width - e - 8 * u),
                 gy = fmin(fmax(y + server->menu.grab_y, top), bottom);
    if (down) { /* only the layer moves, nothing is drawn */
      put_handle(server, NULL, true, gx, gy);
      break;
    }
    server->menu.phase = DONE;
    server->menu.left = gx < panel->width / 2.0;
    server->menu.place =
        (int)fmin(lround((gy - top) / (bottom - top) * 1000), 999);
    server->menu.placed = true;
    ask(server, CONTROL_BUTTON,
        server->menu.place + (server->menu.left ? 0 : 1000));
    break;
  }
  case DONE:
    break;
  }
  if (!down) {
    stop_hold(server);
    server->menu.target = NOTHING;
    menu_draw(server);
  }
}

/* Whether x, y is in More's window onto its list. */
static bool on_list(const struct server *server, double x, double y) {
  const double u = u_of(server->panel);
  double cx, cy;
  card_corner(server, &cx, &cy);
  x = (x - cx) / u - MENU_LIST_X;
  y = (y - cy) / u - MENU_LIST_Y;
  return server->menu.tab == MENU_MORE && x >= 0 && x <= MENU_LIST_W &&
         y >= 0 && y <= MENU_LIST_H;
}

/* A finger that went down on the list and moved past the slop scrolls it, from
 * then on wherever it goes, and does nothing when it lifts. A step is drawn
 * once per read of the touchscreen, from the kept card: drawn whole for each
 * packet, it took 33 ms on the A16, whose packets come every 8, and the list
 * went on scrolling for seconds after the finger lifted. */
static void list_finger(struct server *server, double x, double y) {
  const double u = u_of(server->panel);
  if (MENU_LIST_MOST <= 0 ||
      !on_list(server, server->menu.press_x, server->menu.press_y))
    return;
  if (server->menu.target != SCROLL &&
      hypot(x - server->menu.press_x, y - server->menu.press_y) <=
          MENU_SLOP * u)
    return;
  const bool first = server->menu.target != SCROLL;
  server->menu.target = SCROLL;
  const double dy = (y - server->menu.press_y) / u; /* down: back up */
  const double travel = fabs(dy) > MENU_SLOP ? dy - copysign(MENU_SLOP, dy) : 0;
  server->menu.scroll =
      fmin(fmax(server->menu.scroll0 - travel, 0), MENU_LIST_MOST);
  if (first)
    menu_draw(server); /* the row it went down on is no longer pressed */
  else if (!server->menu.scroll_queued)
    server->menu.scroll_queued =
        wl_event_loop_add_idle(server->loop, scrolled, server) != NULL;
}

void menu_finger(struct server *server, bool down, double x, double y) {
  const int target = server->menu.target;
  server->menu.last_x = x;
  server->menu.last_y = y;
  awake(server);
  if (target == HANDLE) {
    handle_finger(server, down, x, y);
    return;
  }
  if (down) {
    list_finger(server, x, y);
    return;
  }
  const int lifted = card_target(server, x, y);
  server->menu.target = NOTHING;
  if (target == NOTHING && lifted == NOTHING) { /* beside it: done */
    server->menu.open = false;
    menu_draw(server);
    return;
  }
  if (target >= TAB && target < TAB + MENU_TABS && target == lifted) {
    server->menu.tab = target - TAB; /* drawn once, on its new tab */
    server->menu.scroll = 0;
    menu_draw(server);
    return;
  }
  /* A choice stays pressed until zygone's answer draws it made: drawn plain
   * in between, it flashed off first. */
  const bool choice = target == CUTOUT || target == KEYBOARD_ROW ||
                      ((target == TOUCHSCREEN || target == TOUCHPAD) &&
                       server->pad.on != (target == TOUCHPAD));
  if (!choice || target != lifted)
    menu_draw(server); /* no longer pressed */
  if (target <= HANDLE || target != lifted)
    return;
  /* Taps read at once, after a picture that took long: act() does the first
   * one's work, and another one than that is dropped. Zoom's plus and a tap on
   * the Rotate tab turned the picture. */
  if (server->menu.actions && (server->menu.action != target ||
                               server->menu.action_tab != server->menu.tab))
    return;
  server->menu.action = target;
  server->menu.action_tab = server->menu.tab;
  server->menu.actions +=
      wl_event_loop_add_idle(server->loop, act, server) != NULL;
}
