/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_MENU_H
#define ZG_MENU_H

/* Where the menu's parts are on a panel width by height, for menu.c and for
 * the test that taps them. */

enum menu_row {
  MENU_TURN_LEFT,
  MENU_TURN_RIGHT,
  MENU_LARGER,
  MENU_SMALLER,
  MENU_TOUCHPAD,
  MENU_FASTER,
  MENU_SLOWER,
  MENU_LEAVE,
  MENU_CLOSE,
  MENU_ROWS
};

/* The splash's unit: its design is 360 by 780. */
static inline double menu_u(int width, int height) {
  const double a = width / 360.0, b = height / 780.0;
  return a < b ? a : b;
}

/* A button's middle. Row -1 is the title's. */
static inline double menu_row_y(int width, int height, int row) {
  return height / 2.0 +
         (row - (MENU_ROWS - 2) / 2.0) * 56 * menu_u(width, height);
}

/* How wide a button is. They are 44 tall. */
static inline double menu_button_width(int width, int height) {
  const double u = menu_u(width, height);
  return 280 * u < width - 48 * u ? 280 * u : width - 48 * u;
}

/* The handle: on the left edge, in the middle. A finger lands on it a little
 * outside what is drawn. */
#define MENU_HANDLE_THICK 6
#define MENU_HANDLE_LONG 48
static inline int menu_on_handle(int width, int height, double x, double y) {
  const double u = menu_u(width, height), dy = y - height / 2.0;
  return x < 28 * u && dy > -40 * u && dy < 40 * u;
}

#endif
