/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_RING_H
#define ZG_RING_H

#include "panel.h"

/* Pictures of our own that take turns on a panel: one is shown, one is on its
 * way there, one waits for that, one is drawn. With three, nine frames of ten
 * waited 6 ms for one to come back. While the others are shown, each misses
 * what is drawn, and remembers where. */
#define RING_SIZE 4

struct ring {
  struct rect missed[RING_SIZE];
  bool away[RING_SIZE]; /* the panel has it, or we draw into it */
};

/* None has anything of all yet. */
void ring_init(struct ring *ring, struct rect all);
/* A picture that is not away, or -1 while there is none. It is away from now
 * on. *damage is what changed since the last one, and grows by what this one
 * missed: that much has to be drawn into it. */
int ring_take(struct ring *ring, struct rect *damage);
void ring_back(struct ring *ring, int which);

#endif
