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
/* Turns the picture to turn degrees clockwise on the glass, and shows it zoom
 * percent as large: panel_view(), and our own pictures are made again at the
 * new size. Tell the server after. */
void layer_view(struct panel *panel, int turn, int zoom);

#endif
