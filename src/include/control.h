/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_CONTROL_H
#define ZG_CONTROL_H

#include <stdint.h>

/* Between zygone, which is root, and its screen process, which is not. A
 * SOCK_SEQPACKET pair: either side ending ends the other.
 *
 * The screen sends one CONTROL_PICTURE when a guest has something to show.
 * zygone answers with a struct control_show once the panel is ours, and the
 * touchscreen's descriptor with it, if any. */
#define CONTROL_PICTURE 'P'

struct control_show {
  int32_t backlight; /* 0 to 255, or -1 to leave it alone */
  int32_t touch_max_x, touch_max_y;
};

#endif
