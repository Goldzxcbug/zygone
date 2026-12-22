/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_CLAWD_H
#define ZG_CLAWD_H

/* Clawd runs in and dances (show.h) as an ordinary Wayland client of the screen
 * at socket (an absolute path). Returns a process exit code.
 *
 * With status, the splash's line ("Starting Debian 13"), the splash (splash.h)
 * is shown in his place, its bar draining over seconds, and it goes when
 * another window comes. NULL for Clawd. */
int clawd_run(const char *socket, int seconds, const char *status);

#endif
