/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef ZG_GUEST_FILES_H
#define ZG_GUEST_FILES_H

/* What a guest finds inside its own root. */
#define GUEST_DIR "/run/zygone"
#define GUEST_SOCKET GUEST_DIR "/wayland-0"
#define GUEST_SPEAKER GUEST_DIR "/speaker"
#define GUEST_ENV GUEST_DIR "/env"

#endif
