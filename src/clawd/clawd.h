/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_CLAWD_H
#define ZG_CLAWD_H

/* Clawd walks, hops and blinks as an ordinary Wayland client of the screen at
 * socket (an absolute path). Returns a process exit code. */
int clawd_run(const char *socket, int seconds);

#endif
