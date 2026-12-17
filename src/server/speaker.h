/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_SPEAKER_H
#define ZG_SPEAKER_H

#include <jni.h>
#include <stdbool.h>

/* Plays what comes out of a pipe, in a thread of its own, until the process
 * ends: 48000 Hz, stereo, signed 16 bit, little endian. */
bool speaker_start(JavaVM *vm, int pipe_fd);

#endif
