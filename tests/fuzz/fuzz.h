/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* What the fuzzers share: the world of shim.c, and world.c's server on a panel
 * that is memory. */
#ifndef ZG_FUZZ_H
#define ZG_FUZZ_H

#include "../../src/include/control.h"
#ifndef FUZZ_DAEMON /* which has nothing of the server's */
#include "../../src/server/internal.h"
#endif

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <time.h>

/* What must never happen, whatever a client does. */
#define MUST(what)                                                             \
  do {                                                                         \
    if (!(what)) {                                                             \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #what);        \
      abort();                                                                 \
    }                                                                          \
  } while (0)

/* sanitizer/asan_interface.h, which clang's package may be without */
void __asan_poison_memory_region(const volatile void *at, size_t size);
void __asan_unpoison_memory_region(const volatile void *at, size_t size);
void *__asan_region_is_poisoned(void *at, size_t size);

/* shim.c */
void shim_begin(uint32_t seed);
void shim_end(void);
void shim_later(int64_t ms);
/* A file that is readable once somebody calls shim_signal(), as a GPU's fence.
 * Its number is the caller's to close. */
int shim_fence(void);
void shim_signal(int which); /* the oldest when 0; none left: nothing */
bool shim_signal_all(void);
int shim_dmabuf(size_t size, bool old_kernel);
bool shim_is_dmabuf(int fd);
void shim_draws(int dmabuf); /* a GPU draws into it, until a shim_signal() */
extern bool shim_kgsl;
extern int shim_no_memory; /* counts down, and then the server gets none once */
int shim_open_files(bool say);
int fuzz_clock(clockid_t clock, struct timespec *now);

#ifndef FUZZ_DAEMON

/* world.c */
struct world {
  struct panel panel;
  struct server *server;
  int touch, control; /* our ends: the touchscreen's and the control pipe's */
  int devices[4];     /* the others', -1 for none */
  bool stopped;
};
extern struct world world;

enum { DEVICE_MICE, DEVICE_PAD, DEVICE_PEN, DEVICE_KEYS };

/* 8 bytes: the glass and what this phone can do */
#define WORLD_BYTES 8
void world_begin(const uint8_t *shape);
void world_turn(void);    /* the server reads what is there, once */
void world_vsync(void);   /* the panel's next refresh starts */
void world_release(void); /* the panel gives back what it showed longest */
void world_ask(int what, int value); /* what zygone, or a phone, would do */
void world_device(int which, const uint8_t *shape); /* plugs it in, or out */
void world_events(int fd, const int (*events)[3], int count);
bool world_reads(ino_t file); /* the panel, right now */
void world_end(void);         /* with every client gone, and checks */
#endif

#endif
