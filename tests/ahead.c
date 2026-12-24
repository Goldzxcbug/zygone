/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* A client whose GPU is slower than its CPU, with the fences that a GPU's
 * driver puts on its dma-bufs. The GPU is a thread of ours: /dev/udmabuf makes
 * the buffers, and sw_sync in the kernel's debugfs the fences.
 *
 * usage: ahead SOCKET IMAGE WIDTH HEIGHT stuck|late
 * stuck: fences that never signal, a new one again and again. The server has to
 * answer meanwhile, and to show something.
 * late: one picture, on a fake panel with FENCE_MS=600, which makes the fence.
 * Copied before that, it has to be copied again. No sw_sync needed. */
#include <fcntl.h>
#include <linux-dmabuf-client-protocol.h>
#include <linux/dma-buf.h>
#include <linux/udmabuf.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

#define SW_SYNC "/sys/kernel/debug/sync/sw_sync"
#define XRGB8888 0x34325258
#define SIZE 64
#define PAD 16 /* fake_panel.c's */

/* drivers/dma-buf/sw_sync.c, in no header */
struct sw_sync_create_fence_data {
  uint32_t value;
  char name[32];
  int32_t fence;
};
#define SW_SYNC_IOC_CREATE_FENCE _IOWR('W', 0, struct sw_sync_create_fence_data)
#define SW_SYNC_IOC_INC _IOW('W', 1, uint32_t)

static struct wl_compositor *compositor;
static struct xdg_wm_base *base;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static int timeline;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
  (void)data;
  (void)version;
  if (!strcmp(interface, wl_compositor_interface.name))
    compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
  else if (!strcmp(interface, xdg_wm_base_interface.name))
    base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
  else if (!strcmp(interface, zwp_linux_dmabuf_v1_interface.name))
    dmabuf =
        wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface, 3);
}
static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}
static const struct wl_registry_listener registry_listener = {global,
                                                              global_remove};

static void configure(void *data, struct xdg_surface *xdg, uint32_t serial) {
  (void)data;
  xdg_surface_ack_configure(xdg, serial);
}
static const struct xdg_surface_listener surface_listener = {configure};

static int64_t now_ms(void) {
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static void check(int result, const char *what) {
  if (result < 0) {
    perror(what);
    exit(1);
  }
}

struct picture {
  int fd;
  struct wl_buffer *buffer;
};

/* All of it in one colour. */
static struct picture make(uint32_t pixel) {
  const size_t size = SIZE * SIZE * 4;
  const int device = open("/dev/udmabuf", O_RDWR | O_CLOEXEC),
            memory = memfd_create("ahead", MFD_ALLOW_SEALING | MFD_CLOEXEC);
  check(device, "/dev/udmabuf");
  check(ftruncate(memory, (off_t)size), "ftruncate");
  check(fcntl(memory, F_ADD_SEALS, F_SEAL_SHRINK), "seal");
  for (size_t i = 0; i < size; i += sizeof(pixel))
    check((int)pwrite(memory, &pixel, sizeof(pixel), (off_t)i), "write");
  struct picture made = {
      .fd = ioctl(device, UDMABUF_CREATE,
                  &(struct udmabuf_create){.memfd = (uint32_t)memory,
                                           .flags = UDMABUF_FLAGS_CLOEXEC,
                                           .size = size})};
  check(made.fd, "UDMABUF_CREATE");
  close(device);
  close(memory);
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  zwp_linux_buffer_params_v1_add(params, made.fd, 0, 0, SIZE * 4, 0, 0);
  made.buffer =
      zwp_linux_buffer_params_v1_create_immed(params, SIZE, SIZE, XRGB8888, 0);
  zwp_linux_buffer_params_v1_destroy(params);
  return made;
}

/* The GPU's job number job draws into it. */
static void submit(int fd, uint32_t job) {
  struct sw_sync_create_fence_data fence = {.value = job, .name = "ahead"};
  check(ioctl(timeline, SW_SYNC_IOC_CREATE_FENCE, &fence), "fence");
  check(ioctl(fd, DMA_BUF_IOCTL_IMPORT_SYNC_FILE,
              &(struct dma_buf_import_sync_file){.flags = DMA_BUF_SYNC_WRITE,
                                                 .fd = fence.fence}),
        "import");
  close(fence.fence);
}

static void show(struct wl_surface *surface, struct wl_buffer *buffer) {
  wl_surface_attach(surface, buffer, 0, 0);
  wl_surface_damage(surface, 0, 0, SIZE, SIZE);
  wl_surface_commit(surface);
}

/* Four seconds of pictures that are never finished, a new one each 300 ms. */
static int stuck(struct wl_display *display, struct wl_surface *surface,
                 const char *image, off_t middle) {
  const int fd = open(image, O_RDONLY | O_CLOEXEC);
  check(fd, image);
  const int64_t start = now_ms();
  int64_t worst = 0, shown = 0;
  for (int i = 0; now_ms() - start < 4000; i++) {
    if (i % 6 == 0) {
      const struct picture picture = make(0xff00ff00u);
      submit(picture.fd, 1);
      show(surface, picture.buffer);
      close(picture.fd);
    }
    const int64_t asked = now_ms();
    check(wl_display_roundtrip(display), "the server ended us");
    if (now_ms() - asked > worst)
      worst = now_ms() - asked;
    uint32_t pixel = 0;
    check((int)pread(fd, &pixel, sizeof(pixel), middle), image);
    if (!shown && pixel == 0xff00ff00u)
      shown = now_ms() - start;
    usleep(50000);
  }
  /* Linux 6.8 hangs when a timeline is closed with fences of it open. */
  const uint32_t all = 1;
  check(ioctl(timeline, SW_SYNC_IOC_INC, &all), "signal");
  printf("%lld ms for an answer at worst, on the panel after %lld ms\n",
         (long long)worst, (long long)shown);
  return worst > 800 || !shown || shown > 2500;
}

/* The GPU is at it for 600 ms, and draws the last of it at 400. */
static int late(struct wl_display *display, struct wl_surface *surface,
                const char *image, off_t middle) {
  const int fd = open(image, O_RDONLY | O_CLOEXEC);
  check(fd, image);
  const struct picture picture = make(0xffff0000u);
  uint32_t *pixels = mmap(NULL, SIZE * SIZE * 4, PROT_READ | PROT_WRITE,
                          MAP_SHARED, picture.fd, 0);
  check(pixels == MAP_FAILED ? -1 : 0, "mmap");
  show(surface, picture.buffer);
  check(wl_display_roundtrip(display), "the server ended us");
  usleep(400000);
  for (int i = 0; i < SIZE * SIZE; i++)
    pixels[i] = 0xff00ff00u;
  uint32_t pixel = 0;
  for (int i = 0; i < 20 && pixel != 0xff00ff00u; i++) {
    usleep(100000);
    check(wl_display_roundtrip(display), "the server ended us");
    check((int)pread(fd, &pixel, sizeof(pixel), middle), image);
  }
  printf("the panel shows %08x\n", pixel);
  return pixel != 0xff00ff00u;
}

int main(int argc, char **argv) {
  struct wl_display *display = argc > 5 ? wl_display_connect(argv[1]) : NULL;
  const bool is_late = argc > 5 && !strcmp(argv[5], "late");
  timeline = is_late ? -1 : open(SW_SYNC, O_RDWR | O_CLOEXEC);
  check(is_late ? 0 : timeline, SW_SYNC);
  check(display ? 0 : -1, "connect");
  wl_registry_add_listener(wl_display_get_registry(display), &registry_listener,
                           NULL);
  wl_display_roundtrip(display);
  struct wl_surface *surface = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(base, surface);
  xdg_surface_add_listener(xdg, &surface_listener, NULL);
  xdg_surface_get_toplevel(xdg);
  wl_surface_commit(surface);
  wl_display_roundtrip(display);
  /* A small window sits in the middle of the panel. */
  const int width = atoi(argv[3]), height = atoi(argv[4]);
  return (is_late ? late
                  : stuck)(display, surface, argv[2],
                           (off_t)(height / 2 * (width + PAD) + width / 2) * 4);
}
