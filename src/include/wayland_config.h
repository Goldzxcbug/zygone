/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What wayland's meson.build would find out on every system we build for: Linux with glibc or
 * musl, and Android 10 and newer. Not gettid(), which musl has from 1.2.2 on and only
 * WAYLAND_DEBUG=thread_id asks for. */
#define PACKAGE "wayland"
#define PACKAGE_VERSION ZG_WAYLAND_VERSION
#define HAVE_SYS_PRCTL_H 1
#define HAVE_ACCEPT4 1
#define HAVE_MKOSTEMP 1
#define HAVE_POSIX_FALLOCATE 1
#define HAVE_PRCTL 1
#define HAVE_MEMFD_CREATE 1
#define HAVE_MREMAP 1
#define HAVE_STRNDUP 1
