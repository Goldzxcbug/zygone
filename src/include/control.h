/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_CONTROL_H
#define ZG_CONTROL_H

#include <stdint.h>

/* Between zygone, which is root, and its screen process, which is not. A
 * SOCK_SEQPACKET pair: either side ending ends the other.
 *
 * The screen sends one CONTROL_PICTURE when a guest has something to show.
 * zygone answers with CONTROL_SHOW once the panel is ours, and sends the others
 * after that. */
#define CONTROL_PICTURE 'P'

enum control_type {
  CONTROL_SHOW,   /* with the touchscreen's descriptor, if any */
  CONTROL_DEVICE, /* with the descriptor of a keyboard or a mouse */
  CONTROL_SLEEP,  /* the panel goes off */
  CONTROL_WAKE,
  CONTROL_MOUSE,  /* a new speed */
  CONTROL_VOLUME, /* louder or quieter */
};

struct control_message {
  int32_t type;
  int32_t backlight; /* SHOW, WAKE: 0 to 255, or -1 to leave it alone */
  int32_t touch_max_x, touch_max_y; /* SHOW */
  int32_t keyboard, mouse;          /* DEVICE: which of them it is */
  int32_t speed;                    /* MOUSE: in percent */
  int32_t louder;                   /* VOLUME: 1 or -1 */
};

#endif
