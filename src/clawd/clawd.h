/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_CLAWD_H
#define ZG_CLAWD_H

/* Clawd walks, hops and blinks as an ordinary Wayland client of the screen at
 * socket (an absolute path). Returns a process exit code.
 *
 * With waiting_for, the name of a guest, the splash (splash.h) is shown in his
 * place, its bar draining over seconds, and it goes when another window comes.
 * NULL for Clawd. */
int clawd_run(const char *socket, int seconds, const char *waiting_for);

#endif
