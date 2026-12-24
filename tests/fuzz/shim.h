/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Compiled into the server and libwayland before their own first line, for the
 * fuzzers only: the clock stands still until the input moves it, no wait takes
 * time, a sealed memfd is a dma-buf, any file is kgsl, the memory a client
 * shares ends where it says, so that a read past it is seen, and there is none
 * left for the server when the input says so. */
#ifndef ZG_FUZZ_SHIM_H
#define ZG_FUZZ_SHIM_H

#include <poll.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <sys/vfs.h>
#include <time.h>
#include <wayland-server-core.h>

int fuzz_clock(clockid_t clock, struct timespec *now);
int fuzz_timer_create(void);
int fuzz_timer_set(int fd, const struct itimerspec *at);
int fuzz_poll(struct pollfd *fds, nfds_t count, int ms);
int fuzz_ioctl(int fd, unsigned long request, void *arg);
int fuzz_fstatfs(int fd, struct statfs *fs);
void *fuzz_mmap(void *at, size_t size, int prot, int flags, int fd, off_t from);
int fuzz_munmap(void *at, size_t size);
void *fuzz_mremap(void *at, size_t size, size_t now);
struct wl_event_source *fuzz_add_fd(struct wl_event_loop *loop, int fd,
                                    uint32_t mask, wl_event_loop_fd_func_t func,
                                    void *data);
void *fuzz_alloc(void *was, size_t count, size_t size, bool clean);
void fuzz_stop(struct wl_display *display);

#define clock_gettime(clock, now) fuzz_clock(clock, now)
#define timerfd_create(clock, flags) fuzz_timer_create()
#define timerfd_settime(fd, flags, at, old) fuzz_timer_set(fd, at)
#define poll(fds, count, ms) fuzz_poll(fds, count, ms)
#define ioctl(fd, request, arg) fuzz_ioctl(fd, request, (void *)(arg))
#define fstatfs(fd, fs) fuzz_fstatfs(fd, fs)
#define mmap(at, size, prot, flags, fd, from)                                  \
  fuzz_mmap(at, size, prot, flags, fd, from)
#define munmap(at, size) fuzz_munmap(at, size)
#define mremap(at, size, now, flags) fuzz_mremap(at, size, now)
#ifndef FUZZ_LIBWAYLAND /* which defines it */
#define wl_event_loop_add_fd(loop, fd, mask, func, data)                       \
  fuzz_add_fd(loop, fd, mask, func, data)
#define calloc(count, size) fuzz_alloc(NULL, count, size, true)
#define malloc(size) fuzz_alloc(NULL, 1, size, false)
#define realloc(was, size) fuzz_alloc(was, 1, size, false)
#define wl_display_terminate(display) fuzz_stop(display)
#endif

#endif
