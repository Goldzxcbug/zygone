/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "ring.h"

#include "internal.h"

void ring_init(struct ring *ring, struct rect all) {
  for (int i = 0; i < RING_SIZE; i++) {
    ring->missed[i] = all;
    ring->away[i] = false;
  }
}

int ring_take(struct ring *ring, struct rect *damage) {
  int which = 0;
  while (which < RING_SIZE && ring->away[which])
    which++;
  if (which == RING_SIZE)
    return -1;
  for (int i = 0; i < RING_SIZE; i++)
    if (i != which)
      ring->missed[i] = rect_union(ring->missed[i], *damage);
  *damage = rect_union(*damage, ring->missed[which]);
  ring->missed[which] = (struct rect){0};
  ring->away[which] = true;
  return which;
}

void ring_back(struct ring *ring, int which) { ring->away[which] = false; }
