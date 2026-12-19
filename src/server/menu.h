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

#define MENU_EDGE 12   /* from the glass's edges: curved ones lose touches */
#define MENU_BUTTON 40 /* the floating button, square */
#define MENU_BUTTON_REACH 30 /* a finger takes it this far from its middle */
#define MENU_DRAG 8          /* past this it is a drag, not a tap */
#define MENU_CARD_W 332
#define MENU_CARD_H 206
#define MENU_GAP 8 /* between the button and the card */

enum menu_tab { MENU_ROTATE, MENU_ZOOM, MENU_POINTER, MENU_ANDROID, MENU_TABS };

/* A tab: 71 by 60, at y 12. */
static inline double menu_tab_x(int tab) { return 12 + tab * 79; }
#define MENU_TAB_Y 12
#define MENU_TAB_W 71
#define MENU_TAB_H 60
/* The stage below the tabs. */
#define MENU_STAGE_X 12
#define MENU_STAGE_Y 76
/* Round keys on Rotate and Zoom, 64 across, in stage coordinates. */
#define MENU_KEY_Y 59
#define MENU_KEY_LEFT 36
#define MENU_KEY_RIGHT 272
#define MENU_KEY_D 64

/* The button's middle where it was put: on the left or the right, place of
 * 1000 of the way down what it can reach. */
static inline void menu_button_at(int width, int height, int right, int place,
                                  double *x, double *y) {
  const double u = menu_u(width, height),
               near = (MENU_EDGE + MENU_BUTTON / 2) * u;
  *x = right ? width - near : near;
  *y = near + (height - 2 * near) * place / 1000;
}

/* The card's top left, next to a button whose middle is at bx, by. */
static inline void menu_card_at(int width, int height, double bx, double by,
                                double *x, double *y) {
  const double u = menu_u(width, height), e = MENU_EDGE * u,
               w = MENU_CARD_W * u, h = MENU_CARD_H * u,
               off = (MENU_BUTTON / 2 + MENU_GAP) * u;
  double cx, cy;
  if (width <= height) { /* above or below it */
    cx = (width - w) / 2;
    cy = by < height / 2.0 ? by + off : by - off - h;
  } else { /* beside it */
    cx = bx > width / 2.0 ? bx - off - w : bx + off;
    cy = by - h / 2;
  }
  *x = cx < e ? e : cx > width - e - w ? width - e - w : cx;
  *y = cy < e ? e : cy > height - e - h ? height - e - h : cy;
}

/* Where it starts: on the right, at the height of a thumb. */
#define MENU_RIGHT 1
#define MENU_PLACE 720

#endif
