/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* For a phone: one fullscreen window whose picture is in a dma-heap's memory,
 * as a GPU's would be, so Zygone shows it without a copy. The left half is
 * red, the right half blue, to see whether anything swaps them, and the top
 * eighth green, to see whether anything turns it upside down.
 *
 * WAYLAND_DISPLAY=... DMA_HEAP=/dev/dma_heap/system heap-client [SECONDS]
 * ALIGN (pixels, 64 when not set) is the row length gralloc would give. Before
 * Linux 5.6 there are no dma-heaps: DMA_HEAP=/dev/ion uses ION, with the heaps
 * in ION_HEAPS (a mask, 1 when not set). With FLIP set it shows two buffers of
 * that memory in turn, one each frame, and prints how many frames it got. */
#include <fcntl.h>
#include <linux-dmabuf-client-protocol.h>
#include <linux/dma-buf.h>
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

/* linux/dma-heap.h, which the static toolchain's headers predate (5.6). */
struct dma_heap_allocation_data {
  uint64_t len;
  uint32_t fd, fd_flags;
  uint64_t heap_flags;
};
#define DMA_HEAP_IOCTL_ALLOC _IOWR('H', 0x0, struct dma_heap_allocation_data)

/* linux/ion.h of Linux 4.12 to 5.10, gone from the toolchain's headers. */
struct ion_allocation_data {
  uint64_t len;
  uint32_t heap_id_mask, flags, fd, unused;
};
#define ION_IOC_ALLOC _IOWR('I', 0, struct ion_allocation_data)

#define XRGB8888 0x34325258
#define RED 0x00ff0000u /* XRGB8888: bytes B, G, R, X */
#define BLUE 0x000000ffu
#define GREEN 0x0000ff00u

static struct wl_compositor *compositor;
static struct xdg_wm_base *base;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static int width, height;
static int configured;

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

static void ping(void *data, struct xdg_wm_base *wm, uint32_t serial) {
  (void)data;
  xdg_wm_base_pong(wm, serial);
}
static const struct xdg_wm_base_listener base_listener = {ping};

static void surface_configure(void *data, struct xdg_surface *xdg,
                              uint32_t serial) {
  (void)data;
  xdg_surface_ack_configure(xdg, serial);
  configured = 1;
}
static const struct xdg_surface_listener surface_listener = {surface_configure};

static void size(void *data, struct xdg_toplevel *toplevel, int32_t w,
                 int32_t h, struct wl_array *states) {
  (void)data;
  (void)toplevel;
  (void)states;
  if (w > 0 && h > 0)
    width = w, height = h;
}
static void frame_done(void *data, struct wl_callback *callback,
                       uint32_t time) {
  (void)time;
  *(int *)data = 1;
  wl_callback_destroy(callback);
}
static const struct wl_callback_listener frame_listener = {frame_done};

static void closed(void *data, struct xdg_toplevel *toplevel) {
  (void)data;
  (void)toplevel;
  exit(0);
}
static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = size, .close = closed};

int main(int argc, char **argv) {
  const int seconds = argc > 1 ? atoi(argv[1]) : 20;
  const char *heap =
      getenv("DMA_HEAP") ? getenv("DMA_HEAP") : "/dev/dma_heap/system";
  const int align = getenv("ALIGN") ? atoi(getenv("ALIGN")) : 64;
  struct wl_display *display = wl_display_connect(NULL);
  if (!display) {
    fprintf(stderr, "no Wayland display\n");
    return 1;
  }
  wl_registry_add_listener(wl_display_get_registry(display), &registry_listener,
                           NULL);
  wl_display_roundtrip(display);
  if (!compositor || !base || !dmabuf) {
    fprintf(stderr, "the server lacks compositor, xdg_wm_base or dmabuf\n");
    return 1;
  }
  xdg_wm_base_add_listener(base, &base_listener, NULL);
  struct wl_surface *surface = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(base, surface);
  xdg_surface_add_listener(xdg, &surface_listener, NULL);
  struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg);
  xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
  wl_surface_commit(surface);
  while (!configured && wl_display_dispatch(display) >= 0)
    ;
  if (width <= 0 || height <= 0) {
    fprintf(stderr, "no size from the server\n");
    return 1;
  }

  const int row = (width + align - 1) / align * align; /* in pixels */
  const size_t page = (size_t)sysconf(_SC_PAGESIZE);
  const size_t bytes =
      ((size_t)row * 4 * (size_t)height + page - 1) / page * page;
  const int heap_fd = open(heap, O_RDONLY | O_CLOEXEC);
  int buffer_fd = -1;
  if (heap_fd >= 0 && strstr(heap, "/ion")) {
    struct ion_allocation_data ion = {
        .len = bytes,
        .heap_id_mask = getenv("ION_HEAPS")
                            ? (uint32_t)strtoul(getenv("ION_HEAPS"), NULL, 0)
                            : 1};
    if (ioctl(heap_fd, ION_IOC_ALLOC, &ion) == 0)
      buffer_fd = (int)ion.fd;
  } else if (heap_fd >= 0) {
    struct dma_heap_allocation_data alloc = {.len = bytes,
                                             .fd_flags = O_RDWR | O_CLOEXEC};
    if (ioctl(heap_fd, DMA_HEAP_IOCTL_ALLOC, &alloc) == 0)
      buffer_fd = (int)alloc.fd;
  }
  if (buffer_fd < 0) {
    perror(heap);
    return 1;
  }
  uint32_t *pixels =
      mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, buffer_fd, 0);
  if (pixels == MAP_FAILED) {
    perror("mmap");
    return 1;
  }
  struct dma_buf_sync sync = {.flags = DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE};
  ioctl(buffer_fd, DMA_BUF_IOCTL_SYNC, &sync);
  for (int y = 0; y < height; y++)
    for (int x = 0; x < row; x++)
      pixels[(size_t)y * (size_t)row + (size_t)x] = y < height / 8  ? GREEN
                                                    : x < width / 2 ? RED
                                                                    : BLUE;
  sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
  ioctl(buffer_fd, DMA_BUF_IOCTL_SYNC, &sync);

  /* Two of the same memory: the server takes each as a picture of its own. */
  struct wl_buffer *buffers[2];
  for (int i = 0; i < 2; i++) {
    struct zwp_linux_buffer_params_v1 *params =
        zwp_linux_dmabuf_v1_create_params(dmabuf);
    zwp_linux_buffer_params_v1_add(params, buffer_fd, 0, 0, (uint32_t)row * 4,
                                   0, 0);
    buffers[i] = zwp_linux_buffer_params_v1_create_immed(params, width, height,
                                                         XRGB8888, 0);
  }
  wl_surface_attach(surface, buffers[0], 0, 0);
  wl_surface_damage(surface, 0, 0, width, height);
  wl_surface_commit(surface);
  printf("%dx%d, rows of %d pixels, from %s; green top, red left, blue right\n",
         width, height, row, heap);
  fflush(stdout);
  wl_display_flush(display);
  if (!getenv("FLIP")) {
    sleep((unsigned)seconds);
    return 0;
  }
  const time_t end = time(NULL) + seconds;
  int frames = 0;
  while (time(NULL) < end) {
    int done = 0;
    wl_callback_add_listener(wl_surface_frame(surface), &frame_listener, &done);
    wl_surface_attach(surface, buffers[++frames % 2], 0, 0);
    wl_surface_damage(surface, 0, 0, width, height);
    wl_surface_commit(surface);
    while (!done && wl_display_dispatch(display) >= 0)
      ;
  }
  printf("%d frames in %d seconds\n", frames, seconds);
  return 0;
}
