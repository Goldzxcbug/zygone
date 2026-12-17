/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_CLAWD_H
#define ZG_CLAWD_H

/* Clawd walks, hops and blinks as an ordinary Wayland client of the screen at
 * socket (an absolute path). Returns a process exit code.
 *
 * With waiting_for, the name of a guest, he is the splash: he says so, the
 * floor under him is the time that is left, and he goes when another window
 * comes. NULL for none of that. */
int clawd_run(const char *socket, int seconds, const char *waiting_for);

#endif
