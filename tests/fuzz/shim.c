/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "fuzz.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/magic.h>
#include <poll.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#include <sys/vfs.h>
#include <unistd.h>

/* The real ones of what shim.h replaces, which this file is built without. */

static int64_t clock_ns;
static struct {
  int fd;
  int64_t at; /* 0: not set */
} timers[4];
static int timer_count;

#define FENCES 256
static struct {
  int fd;
  ino_t drawn; /* the dma-buf a GPU draws into, or 0 */
} fences[FENCES];
static int fence_count;
static uint32_t dice;
bool shim_kgsl;
int shim_no_memory;

static uint32_t roll(void) { return dice = dice * 1664525u + 1013904223u; }

int fuzz_clock(clockid_t clock, struct timespec *now) {
  (void)clock;
  *now = (struct timespec){clock_ns / 1000000000, clock_ns % 1000000000};
  return 0;
}

static void ring_timers(void) {
  for (int i = 0; i < timer_count; i++)
    if (timers[i].at && timers[i].at <= clock_ns) {
      timers[i].at = 0;
      MUST(eventfd_write(timers[i].fd, 1) == 0);
    }
}

void shim_later(int64_t ms) {
  clock_ns += ms * 1000000;
  ring_timers();
}

/* Closed by the server, and forgotten in shim_end(). */
int fuzz_timer_create(void) {
  MUST(timer_count < 4);
  timers[timer_count].at = 0;
  return timers[timer_count++].fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
}

int fuzz_timer_set(int fd, const struct itimerspec *at) {
  eventfd_t old;
  eventfd_read(fd, &old);
  for (int i = 0; i < timer_count; i++)
    if (timers[i].fd == fd)
      timers[i].at =
          (int64_t)at->it_value.tv_sec * 1000000000 + at->it_value.tv_nsec;
  ring_timers();
  return 0;
}

static ino_t inode(int fd) {
  struct stat st;
  return fstat(fd, &st) == 0 ? st.st_ino : 0;
}

int shim_fence(void) {
  if (fence_count == FENCES)
    shim_signal(0);
  const int fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  fences[fence_count].fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
  fences[fence_count++].drawn = 0;
  return fd;
}

void shim_signal(int which) {
  if (!fence_count)
    return;
  which %= fence_count;
  eventfd_write(fences[which].fd, 1);
  close(fences[which].fd);
  memmove(&fences[which], &fences[which + 1],
          (size_t)(--fence_count - which) * sizeof(fences[0]));
}

bool shim_signal_all(void) {
  const bool any = fence_count > 0;
  while (fence_count)
    shim_signal(0);
  return any;
}

/* A dma-buf's size never changes, and it is the one kind of file here that
 * says so. The other seal says that it is one of an old kernel's. */
int shim_dmabuf(size_t size, bool old_kernel) {
  const int fd = memfd_create("dma-buf", MFD_CLOEXEC | MFD_ALLOW_SEALING);
  MUST(fd >= 0 && ftruncate(fd, (off_t)size) == 0);
  fcntl(fd, F_ADD_SEALS,
        F_SEAL_SHRINK | F_SEAL_GROW | (old_kernel ? F_SEAL_SEAL : 0));
  return fd;
}

bool shim_is_dmabuf(int fd) {
  const int seals = fcntl(fd, F_GET_SEALS);
  return seals > 0 && seals & F_SEAL_SHRINK;
}

void shim_draws(int dmabuf) {
  close(shim_fence());
  fences[fence_count - 1].drawn = inode(dmabuf);
}

static int drawing(int fd) {
  const ino_t file = shim_is_dmabuf(fd) ? inode(fd) : 0;
  for (int i = 0; file && i < fence_count; i++)
    if (fences[i].drawn == file)
      return fences[i].fd;
  return -1;
}

int fuzz_poll(struct pollfd *fds, nfds_t count, int ms) {
  for (nfds_t i = 0; i < count; i++)
    if (drawing(fds[i].fd) >= 0) {
      fds[i].revents = 0;
      return 0;
    }
  const int ready = poll(fds, count, 0);
  if (ready == 0 && ms > 0)
    clock_ns += (int64_t)ms * 1000000; /* a GPU that hangs: it waited in vain */
  return ready;
}

/* epoll takes no memfd: it waits for the fence of the GPU that draws. */
struct wl_event_source *fuzz_add_fd(struct wl_event_loop *loop, int fd,
                                    uint32_t mask, wl_event_loop_fd_func_t func,
                                    void *data) {
  const int fence = drawing(fd);
  return wl_event_loop_add_fd(loop, fence >= 0 ? fence : fd, mask, func, data);
}

int fuzz_fstatfs(int fd, struct statfs *fs) {
  if (!shim_is_dmabuf(fd))
    return fstatfs(fd, fs);
  *fs = (struct statfs){.f_type = fcntl(fd, F_GET_SEALS) & F_SEAL_SEAL
                                      ? ANON_INODE_FS_MAGIC
                                      : DMA_BUF_MAGIC};
  return 0;
}

/* evdev answers anything, kgsl has three contexts that are mostly busy. */
int fuzz_ioctl(int fd, unsigned long request, void *arg) {
  static const int32_t values[] = {0,   1,    2,         5,         9,
                                   15,  16,   -1,        300,       INT32_MAX,
                                   100, 1000, INT32_MIN, INT32_MAX, 40};
  const int count = sizeof(values) / sizeof(values[0]);
  const size_t size = _IOC_SIZE(request);
  if (_IOC_TYPE(request) == 'b') /* a dma-buf's sync */
    return shim_is_dmabuf(fd) ? 0 : (errno = ENOTTY, -1);
  if (_IOC_TYPE(request) == 'E') {
    if (roll() >> 28 == 0)
      return errno = ENODEV, -1;
    if (_IOC_NR(request) == _IOC_NR(EVIOCGMTSLOTS(0))) {
      for (size_t i = 1; i < size / 4; i++)
        ((int32_t *)arg)[i] = values[(roll() >> 16) % count];
    } else if (_IOC_NR(request) == _IOC_NR(EVIOCGKEY(0))) {
      for (size_t i = 0; i < size; i++)
        ((uint8_t *)arg)[i] = (uint8_t)(roll() >> 16);
    } else {
      ((struct input_absinfo *)arg)->value = values[(roll() >> 16) % count];
    }
    return 0;
  }
  if (!shim_kgsl)
    return errno = ENOTTY, -1;
  if (_IOC_TYPE(request) == '>') { /* SYNC_IOC_MERGE */
    if (roll() >> 30 == 0)
      return errno = ENOMEM, -1;
    const int fence = shim_fence();
    memcpy((char *)arg + 36, &fence, sizeof(fence)); /* sync_merge_data */
    return 0;
  }
  unsigned int *words = arg;
  if (_IOC_NR(request) == 0x16) { /* a context's timestamp */
    words[2] = roll() >> 31;
    return words[0] % 200 == 7 ? 0 : (errno = EINVAL, -1);
  }
  if (_IOC_NR(request) == 0x33 && roll() >> 30) { /* a fence for one */
    struct {
      int type;
      unsigned int timestamp, context;
      int *fd;
    } *event = arg;
    *event->fd = shim_fence();
    return 0;
  }
  return errno = EINVAL, -1;
}

/* A page that is nobody's before and after, and the rest of the last page
 * closed to us. */
#define PAGE 4096ul
static size_t whole(size_t size) { return (size + PAGE - 1) & ~(PAGE - 1); }

static void fence_in(char *at, size_t size) {
  __asan_unpoison_memory_region(at, size);
  if (whole(size) > size)
    __asan_poison_memory_region(at + size, whole(size) - size);
}

static char *room(size_t size) {
  char *at = mmap(NULL, whole(size) + 2 * PAGE, PROT_NONE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  return at == MAP_FAILED ? NULL : at + PAGE;
}

void *fuzz_mmap(void *at, size_t size, int prot, int flags, int fd,
                off_t from) {
  if (at) /* libwayland's zeros, over a file that was cut short */
    return mmap(at, size, prot, flags, fd, from);
  char *made = room(size);
  if (!made)
    return MAP_FAILED;
  if (mmap(made, size, prot, flags | MAP_FIXED, fd, from) == MAP_FAILED) {
    const int why = errno;
    munmap(made - PAGE, whole(size) + 2 * PAGE);
    errno = why;
    return MAP_FAILED;
  }
  fence_in(made, size);
  return made;
}

int fuzz_munmap(void *at, size_t size) {
  __asan_unpoison_memory_region(at, whole(size));
  return munmap((char *)at - PAGE, whole(size) + 2 * PAGE);
}

void *fuzz_mremap(void *at, size_t size, size_t now) {
  char *made = room(now);
  if (!made || mremap(at, size, now, MREMAP_MAYMOVE | MREMAP_FIXED, made) ==
                   MAP_FAILED) {
    if (made)
      munmap(made - PAGE, whole(now) + 2 * PAGE);
    return MAP_FAILED;
  }
  fuzz_munmap(at, size);
  fence_in(made, now);
  return made;
}

void *fuzz_alloc(void *was, size_t count, size_t size, bool clean) {
  if (shim_no_memory > 0 && --shim_no_memory == 0)
    return NULL;
  return clean ? calloc(count, size) : realloc(was, count * size);
}

int shim_open_files(bool say) {
  int count = 0;
  DIR *files = opendir("/proc/self/fd");
  const struct dirent *file;
  while (files && (file = readdir(files))) {
    char what[64] = "";
    count++;
    if (say &&
        readlinkat(dirfd(files), file->d_name, what, sizeof(what) - 1) > 0)
      fprintf(stderr, "open: %s %s\n", file->d_name, what);
  }
  if (files)
    closedir(files);
  return count;
}

void shim_begin(uint32_t seed) {
  clock_ns = INT64_C(1000000000000);
  dice = seed;
  timer_count = 0;
}

void shim_end(void) {
  shim_no_memory = 0;
  shim_signal_all();
  timer_count = 0;
}
