/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "show.h"

#include "poses.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

#define COUNT(array) ((int)(sizeof(array) / sizeof((array)[0])))

#define BACKGROUND 0x1e1e1eu

static uint32_t colour_of(char cell) {
  switch (cell) {
  case '#':
    return 0xd77757; /* his body */
  case '+':
    return 0xbd684c; /* the side of it that is turned away */
  case 'o':
    return 0x000000; /* eyes, and the ball's patches */
  case 'w':
    return 0xfdfbf0;
  case 'r':
    return 0xde3e4e; /* the crabs, and embers */
  case 'e':
    return 0xf09c14; /* flames */
  case 'y':
    return 0xf6dc60;
  case 'b':
    return 0xe6b44e; /* broth */
  case 't':
    return 0xbe905e; /* the wooden spoon */
  case 'G':
  case 'f':
    return 0x606a7a; /* the pot, and the kitchen's floor */
  case 'L':
    return 0x9aa0b0; /* the pot's rim, and steam */
  case 'd':
    return 0x4a4e62;
  case 'p':
    return 0xf092c2; /* and the rest of the dance floor's lights */
  case 'g':
    return 0xbef268;
  case 'c':
    return 0x86e6f0;
  case 'v':
    return 0x867ac2;
  default:
    return BACKGROUND; /* never asked for */
  }
}

enum { /* clawd[], in its order */
       STAND,
       BLINK,
       DIP,
       RISE,
       STEP,
       TURN,
       LEAN_FORWARD,
       LEAN_BACK,
       RUN_1,
       RUN_2,
       RUN_3,
       RUN_4,
       BRACE,
       WIGGLE_1,
       WIGGLE_2
};

struct step {
  int pose;
  bool left; /* mirrored, to face left */
  int ms;
};

static const struct step run[] = {{RUN_1, false, 90},
                                  {RUN_2, false, 90},
                                  {RUN_3, false, 90},
                                  {RUN_4, false, 90}};
static const struct step look[] = {
    {STAND, false, 500}, {BLINK, false, 150}, {STAND, false, 350}};
static const struct step dance[] = {
    {RISE, false, 80},          {STEP, false, 90},  {TURN, false, 160},
    {LEAN_FORWARD, false, 160}, {TURN, false, 130}, {LEAN_BACK, false, 170},
    {TURN, false, 150},         {RISE, false, 130}, {DIP, false, 150},
    {RISE, true, 80},           {STEP, true, 90},   {TURN, true, 160},
    {LEAN_FORWARD, true, 160},  {TURN, true, 130},  {LEAN_BACK, true, 170},
    {TURN, true, 150},          {RISE, true, 130},  {DIP, false, 150},
    {STAND, false, 460},        {BLINK, false, 100}};
static const struct step brace[] = {{BRACE, false, 150}};
static const struct step wiggle[] = {{WIGGLE_1, false, 100},
                                     {WIGGLE_2, false, 100}};
static const struct step still[] = {{0, false, 1000}}; /* also STAND */
static const struct step walk[] = {
    {1, false, 90}, {0, false, 90}, {2, false, 90}, {0, false, 90}};
static const struct step stride[] = {{0, false, 150}, {1, false, 150}};
static const struct step play[] = {
    {15, false, 250}, {16, false, 130}, {17, false, 100}, {18, false, 60},
    {19, false, 60},  {20, false, 60},  {0, false, 60},   {1, false, 60},
    {21, false, 60},  {2, false, 60},   {3, false, 60},   {4, false, 60},
    {22, false, 60},  {23, false, 60},  {7, false, 60},   {8, false, 60},
    {24, false, 60},  {25, false, 60},  {26, false, 60},  {27, false, 60},
    {28, false, 60},  {29, false, 60},  {30, false, 60},  {31, false, 60},
    {32, false, 60},  {33, false, 60},  {34, false, 60},  {35, false, 60},
    {36, false, 60},  {37, false, 60},  {38, false, 60},  {39, false, 60},
    {20, false, 60},  {0, false, 60},   {1, false, 60},   {2, false, 60},
    {3, false, 60},   {4, false, 60},   {5, false, 60},   {6, false, 60},
    {7, false, 60},   {8, false, 60},   {9, false, 60},   {10, false, 60},
    {11, false, 60},  {12, false, 60},  {13, false, 60},  {14, false, 100}};
static const struct step cook[] = {
    {0, false, 160},  {1, false, 160},  {2, false, 160},  {3, false, 160},
    {4, false, 160},  {5, false, 160},  {6, false, 160},  {7, false, 160},
    {8, false, 160},  {9, false, 160},  {10, false, 160}, {11, false, 160},
    {12, false, 160}, {13, false, 160}, {14, false, 160}, {15, false, 160}};
static const struct step party[] = {
    {0, false, 85}, {1, false, 85}, {2, false, 85},  {3, false, 85},
    {4, false, 85}, {5, false, 85}, {6, false, 85},  {7, false, 85},
    {8, false, 85}, {9, false, 85}, {10, false, 85}, {11, false, 85}};

/* feet: the rows down to the soles of his feet, which stand on the floor. */
struct sprite {
  const char *cells;
  int rows, cols, feet;
};
#define SPRITE(poses, feet)                                                    \
  {poses[0][0], COUNT(poses[0]), COUNT(poses[0][0]) - 1, feet}
static const struct sprite alone = SPRITE(clawd, 17),
                           with_ball = SPRITE(football, 23),
                           at_stove = SPRITE(kitchen, 17),
                           with_crabs = SPRITE(rave, 30),
                           far_away = SPRITE(small, 10),
                           coming = SPRITE(forward, 17),
                           a_crab = SPRITE(crab, 6),
                           the_floor = SPRITE(ground, 0);

#define LEFT -1000 /* just off the panel, at any size of it */
#define RIGHT 1000

/* x: the sprite's middle, in half cells from the panel's. up: how far the
 * floor it stands on is behind the front one, in cells. wide, tall: percent.
 * sunk: how deep it is in that floor, in cells, and not seen there. */
struct place {
  int x, up, wide, tall, sunk;
};
#define FRONT {0, 0, 100, 100, 0}
#define KITCHEN {0, 4, 100, 100, 0}
#define NO_POT {0, 4, 100, 100, 17}
#define AT_POT {-24, 4, 100, 100, 0}

/* What is on the panel from one ms of the show to another, the later in the
 * list in front. The steps repeat, and it goes from a to b in the first move
 * ms. without: cells that are not drawn, such as him in his kitchen. */
static const struct act {
  int from, to;
  const struct sprite *sprite;
  const struct step *steps;
  int count;
  const char *without;
  int move;
  struct place a, b;
} acts[] = {
#define STEPS(array) array, COUNT(array)
    {0, 2500, &alone, STEPS(run), "", 2500, {LEFT, 0, 100, 100, 0}, FRONT},
    {2500, 3500, &alone, STEPS(look), "", 0, FRONT, FRONT},
    {3500, 6500, &alone, STEPS(dance), "", 0, FRONT, FRONT},
    {6500, 9720, &with_ball, STEPS(play), "", 0, FRONT, FRONT},
    {9720, 9870, &alone, STEPS(brace), "", 0, FRONT, FRONT},
    {9870, 11470, &alone, STEPS(wiggle), "", 0, FRONT, FRONT},
    {11470, 11620, &alone, STEPS(brace), "", 0, FRONT, FRONT},
    {11620, 11920, &alone, STEPS(still), "", 0, FRONT, FRONT},
    {11920,
     13900,
     &alone,
     STEPS(run),
     "",
     1980,
     FRONT,
     {RIGHT, 0, 100, 100, 0}},

    /* The kitchen is further back, where he is small, and he walks to it. */
    {13700,
     22500,
     &the_floor,
     STEPS(still),
     "",
     300,
     {0, 4, 0, 100, 0},
     KITCHEN},
    {22500,
     22800,
     &the_floor,
     STEPS(still),
     "",
     300,
     KITCHEN,
     {0, 4, 0, 100, 0}},
    {14000, 16560, &at_stove, STEPS(cook), "#ot", 480, NO_POT, KITCHEN},
    {14200,
     16300,
     &far_away,
     STEPS(walk),
     "",
     2100,
     {LEFT, 4, 100, 100, 0},
     AT_POT},
    {16300, 16560, &far_away, STEPS(still), "", 0, AT_POT, AT_POT},
    {16560, 21680, &at_stove, STEPS(cook), "", 0, KITCHEN, KITCHEN},
    {21680, 22000, &at_stove, STEPS(cook), "#ot", 0, KITCHEN, KITCHEN},
    {21680, 22000, &far_away, STEPS(still), "", 0, AT_POT, AT_POT},

    /* Forward he starts as wide and tall as he was there, and grows. */
    {22000, 22600, &at_stove, STEPS(cook), "#ot", 600, KITCHEN, NO_POT},
    {22000,
     23200,
     &coming,
     STEPS(stride),
     "",
     1200,
     {-23, 4, 81, 62, 0},
     FRONT},
    {23200, 23400, &alone, STEPS(still), "", 0, FRONT, FRONT},

    /* He pulls the crabs out of the floor, to where the rave has them. */
    {23400, 23700, &alone, STEPS(brace), "", 0, FRONT, FRONT},
    {23700, 24300, &alone, STEPS(wiggle), "", 0, FRONT, FRONT},
    {23700,
     24300,
     &a_crab,
     STEPS(still),
     "",
     400,
     {-30, 0, 100, 100, 7},
     {-30, 0, 100, 100, 0}},
    {23700,
     24300,
     &a_crab,
     STEPS(still),
     "",
     400,
     {30, 0, 100, 100, 7},
     {30, 1, 100, 100, 0}},
    {24300, 28380, &with_crabs, STEPS(party), "", 0, FRONT, FRONT},
    {28380,
     28680,
     &a_crab,
     STEPS(still),
     "",
     300,
     {-30, 0, 100, 100, 0},
     {-30, 0, 100, 100, 7}},
    {28380,
     28680,
     &a_crab,
     STEPS(still),
     "",
     300,
     {30, 1, 100, 100, 0},
     {30, 0, 100, 100, 7}},
    {28380, 28680, &alone, STEPS(still), "", 0, FRONT, FRONT},
    {28680,
     30000,
     &alone,
     STEPS(run),
     "",
     1320,
     FRONT,
     {RIGHT, 0, 100, 100, 0}},
};
#define SHOW_MS 30000

static const struct step *step_at(const struct act *act, int ms) {
  int length = 0;
  for (int i = 0; i < act->count; i++)
    length += act->steps[i].ms;
  ms %= length;
  const struct step *step = act->steps;
  while (ms >= step->ms)
    ms -= step++->ms;
  return step;
}

struct picture {
  uint32_t *pixels;
  int width, height, cell;
};

/* Up to right and bottom, and only what is on the panel. */
static void fill(const struct picture *p, int left, int top, int right,
                 int bottom, uint32_t colour) {
  left = left > 0 ? left : 0;
  right = right < p->width ? right : p->width;
  bottom = bottom < p->height ? bottom : p->height;
  for (int y = top > 0 ? top : 0; y < bottom; y++)
    for (int x = left; x < right; x++)
      p->pixels[(size_t)y * (size_t)p->width + (size_t)x] = colour;
}

static int middle_of(const struct picture *p, const struct place *place,
                     int wide) {
  if (place->x == LEFT)
    return -wide / 2;
  if (place->x == RIGHT)
    return p->width + wide / 2;
  return p->width / 2 + place->x * p->cell / 2;
}

static void draw(const struct picture *p, const struct act *act, int ms) {
  const struct sprite *sprite = act->sprite;
  const struct place *a = &act->a, *b = &act->b;
  const int move = act->move && ms < act->move ? act->move : 1,
            gone = move > 1 ? ms : 1; /* gone of move is the way behind it */
#define BETWEEN(from, to) ((from) + ((to) - (from)) * gone / move)
  const int unit = p->cell;
  const int wide = BETWEEN(sprite->cols * unit * a->wide / 100,
                           sprite->cols * unit * b->wide / 100),
            tall = BETWEEN(sprite->rows * unit * a->tall / 100,
                           sprite->rows * unit * b->tall / 100),
            sunk = BETWEEN(a->sunk * unit, b->sunk * unit),
            floor =
                p->height / 2 + 12 * unit - BETWEEN(a->up * unit, b->up * unit),
            left = BETWEEN(middle_of(p, a, wide), middle_of(p, b, wide)) -
                   wide / 2,
            top = floor - tall * sprite->feet / sprite->rows + sunk;
  const struct step *step = step_at(act, ms);
  const char *cells =
      sprite->cells + step->pose * sprite->rows * (sprite->cols + 1);

  for (int row = 0; row < sprite->rows; row++, cells += sprite->cols + 1) {
    const int y = top + row * tall / sprite->rows;
    int bottom = top + (row + 1) * tall / sprite->rows;
    if (sunk && bottom > floor)
      bottom = floor;
    for (int col = 0, end; col < sprite->cols; col = end) {
      const char cell = cells[step->left ? sprite->cols - 1 - col : col];
      for (end = col + 1; end < sprite->cols; end++) /* as far as it goes */
        if (cells[step->left ? sprite->cols - 1 - end : end] != cell)
          break;
      if (cell != '.' && !strchr(act->without, cell))
        fill(p, left + col * wide / sprite->cols, y,
             left + end * wide / sprite->cols, bottom, colour_of(cell));
    }
  }
}

void show_draw(uint32_t *pixels, int width, int height, long long ms) {
  /* One size of cell for all: the kitchen is 44 wide, and the rave has 30 rows
   * above the floor, which is 12 below the middle, and 2 to spare. */
  const int by_width = width / 44, by_height = height / 40;
  const struct picture picture = {pixels, width, height,
                                  by_width < by_height ? by_width : by_height};
  const int now = (int)(ms % SHOW_MS);
  fill(&picture, 0, 0, width, height, BACKGROUND);
  for (int i = 0; i < COUNT(acts); i++)
    if (now >= acts[i].from && now < acts[i].to)
      draw(&picture, &acts[i], now - acts[i].from);
}
