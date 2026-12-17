/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_LAYER_H
#define ZG_LAYER_H

#include "panel.h"

#include <android/native_window.h>

/* Lets the panel show a GPU's pictures without a copy, in layers above window.
 * Without it they are copied. */
void layer_init(struct panel *panel, ANativeWindow *window);

#endif
