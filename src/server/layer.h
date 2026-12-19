/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_LAYER_H
#define ZG_LAYER_H

#include "panel.h"

#include <android/native_window.h>

/* Gives the panel layers above window: one for pictures that are drawn here,
 * into memory of our own, and where there is a GPU one for its pictures, which
 * are shown as they are. What cannot be made stays as panel has it. */
void layer_init(struct panel *panel, ANativeWindow *window);
/* Turns the picture to turn degrees clockwise on the glass: panel's size swaps,
 * and our own pictures are made again at it. Tell the server after. */
void layer_turn(struct panel *panel, int turn);

#endif
