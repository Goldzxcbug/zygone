/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_MENU_H
#define ZG_MENU_H

/* Where the menu's parts are, for menu.c and for the test that taps them. All
 * sizes are in u, the splash's unit; positions in the card are from its top
 * left. The design: docs/research/menu.md. */

/* The splash's design is 360 by 780. The short side against 360 and the long
 * one against 780, so a turned panel keeps the size of a key under a finger. */
static inline double menu_u(int width, int height) {
  const double s = width < height ? width : height,
               l = width < height ? height : width;
  return s / 360 < l / 780 ? s / 360 : l / 780;
}

#define MENU_EDGE 12 /* from the glass's edges: curved ones lose touches */
#define MENU_CARD_W 332
#define MENU_CARD_H 232

/* The handle on the glass's side: a bar, and a wider and taller place behind it
 * that a finger may land on. Distances are inward from that side. */
#define MENU_BAR_D 4
#define MENU_BAR_W 6
#define MENU_BAR_H 64
#define MENU_LAYER_W 16 /* its layer, which the bar grows in */
#define MENU_LAYER_H 80
#define MENU_ZONE_D 32
#define MENU_ZONE_H 88
#define MENU_CORNER 40   /* the zone keeps this far from the top and bottom */
#define MENU_CARD_IN 14  /* the card from the handle's side, in landscape */
#define MENU_SLOP 8      /* within this a finger has not moved */
#define MENU_SWIPE 16    /* this far inward, the card opens */
#define MENU_HOLD_MS 500 /* this long still, the handle can be moved */

enum menu_tab {
  MENU_ROTATE,
  MENU_ZOOM,
  MENU_TOUCH,
  MENU_SPEED,
  MENU_MORE,
  MENU_TABS
};

/* A tab: 56 by 60, at y 12. */
static inline double menu_tab_x(int tab) { return 12 + tab * 63; }
#define MENU_TAB_Y 12
#define MENU_TAB_W 56
#define MENU_TAB_H 60
/* The stage below the tabs. */
#define MENU_STAGE_X 12
#define MENU_STAGE_Y 89 /* the 118u stages, in the 144u under the tabs */
/* Round keys on Rotate, Zoom and Speed, 64 across, in stage coordinates. */
#define MENU_KEY_Y 59
#define MENU_KEY_LEFT 36
#define MENU_KEY_RIGHT 272
#define MENU_KEY_D 64
/* More's list: rows of 48 in a window of 308 by 144. In a row, from its top
 * left: the brightness keys' middles, 28 across, each taking 44 by 48. */
#define MENU_LIST_X 12
#define MENU_LIST_Y 76
#define MENU_LIST_W 308
#define MENU_LIST_H 144
#define MENU_ROW_H 48
#define MENU_DIMMER_X 194
#define MENU_BRIGHTER_X 282
#define MENU_BRIGHTNESS_LEAST 10 /* the menu never blacks the panel out */
#define MENU_ROWS 4              /* Android, Keyboard, Camera, Brightness */
/* How far the list scrolls, in u. The scroll bar at card x 323 to 326. */
#define MENU_LIST_MOST                                                         \
  (MENU_ROWS * MENU_ROW_H > MENU_LIST_H ? MENU_ROWS * MENU_ROW_H - MENU_LIST_H \
                                        : 0)
#define MENU_SCROLL_X 323

/* The highest and the lowest the handle's middle goes. With Zygone's keyboard
 * up, keyboard pixels tall, its zone stays 8u clear of the keys. */
static inline void menu_handle_range(int width, int height, int keyboard,
                                     double *top, double *bottom) {
  const double u = menu_u(width, height);
  *top = (MENU_CORNER + MENU_ZONE_H / 2) * u;
  *bottom = keyboard > 0 ? height - keyboard - (MENU_ZONE_H / 2 + 8) * u
                         : height - *top;
}

/* The handle's middle where it was put: on the left or the right side, place
 * of 1000 of the way down what it can reach. */
static inline void menu_button_at(int width, int height, int keyboard,
                                  int right, int place, double *x, double *y) {
  const double middle = (MENU_BAR_D + MENU_BAR_W / 2) * menu_u(width, height);
  double top, bottom;
  menu_handle_range(width, height, keyboard, &top, &bottom);
  *x = right ? width - middle : middle;
  *y = top + (bottom - top) * place / 1000;
}

/* Whether a finger at x, y is on the handle whose middle is at bx, by. */
static inline int menu_on_handle(int width, int height, double bx, double by,
                                 double x, double y) {
  const double u = menu_u(width, height), zone = MENU_ZONE_D * u, dy = y - by;
  const int right = bx > width / 2.0;
  return (right ? x >= width - zone : x <= zone) &&
         dy >= -MENU_ZONE_H / 2 * u && dy <= MENU_ZONE_H / 2 * u;
}

/* The card's top left, beside the handle whose middle is at bx, by: centred
 * on a panel standing up, at its side on one lying down, level with it. */
static inline void menu_card_at(int width, int height, double bx, double by,
                                double *x, double *y) {
  const double u = menu_u(width, height), e = MENU_EDGE * u,
               w = MENU_CARD_W * u, h = MENU_CARD_H * u, in = MENU_CARD_IN * u;
  const double cy = by - h / 2;
  *x = width <= height    ? (width - w) / 2
       : bx > width / 2.0 ? width - in - w
                          : in;
  *y = cy < e ? e : cy > height - e - h ? height - e - h : cy;
}

/* Where it starts: on the right, at the height of a thumb. */
#define MENU_RIGHT 1
#define MENU_PLACE 720

#endif
