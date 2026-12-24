/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Clients that try to crash the server. A guest is not trusted, so the worst
 * that may happen to the server is that it ends that client. usage: hostile
 * SOCKET */
#include "../src/server/panel.h"

#include <errno.h>
#include <fcntl.h>
#include <fractional-scale-v1-client-protocol.h>
#include <linux-dmabuf-client-protocol.h>
#include <linux/udmabuf.h>
#include <pointer-constraints-unstable-v1-client-protocol.h>
#include <pointer-gestures-unstable-v1-client-protocol.h>
#include <presentation-time-client-protocol.h>
#include <single-pixel-buffer-v1-client-protocol.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <viewporter-client-protocol.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *base;
static struct zwp_linux_dmabuf_v1 *dmabuf;
static struct wp_viewporter *viewporter;
static struct wp_fractional_scale_manager_v1 *fractional;
static struct wp_single_pixel_buffer_manager_v1 *pixels;
static struct zwp_pointer_constraints_v1 *constraints;
static struct zwp_pointer_gestures_v1 *gestures;
static struct wl_data_device_manager *manager;
static struct wp_presentation *presentation;
static struct wl_output *output;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
  (void)data;
  (void)version;
  if (!strcmp(interface, wl_compositor_interface.name))
    compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 6);
  else if (!strcmp(interface, wl_subcompositor_interface.name))
    subcompositor =
        wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
  else if (!strcmp(interface, wl_shm_interface.name))
    shm = wl_registry_bind(registry, name, &wl_shm_interface, 2);
  else if (!strcmp(interface, wl_seat_interface.name))
    seat = wl_registry_bind(registry, name, &wl_seat_interface, 9);
  else if (!strcmp(interface, xdg_wm_base_interface.name))
    base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 6);
  else if (!strcmp(interface, zwp_linux_dmabuf_v1_interface.name))
    dmabuf =
        wl_registry_bind(registry, name, &zwp_linux_dmabuf_v1_interface, 4);
  else if (!strcmp(interface, wp_viewporter_interface.name))
    viewporter = wl_registry_bind(registry, name, &wp_viewporter_interface, 1);
  else if (!strcmp(interface, wp_single_pixel_buffer_manager_v1_interface.name))
    pixels = wl_registry_bind(registry, name,
                              &wp_single_pixel_buffer_manager_v1_interface, 1);
  else if (!strcmp(interface, wp_fractional_scale_manager_v1_interface.name))
    fractional = wl_registry_bind(registry, name,
                                  &wp_fractional_scale_manager_v1_interface, 1);
  else if (!strcmp(interface, zwp_pointer_constraints_v1_interface.name))
    constraints = wl_registry_bind(registry, name,
                                   &zwp_pointer_constraints_v1_interface, 1);
  else if (!strcmp(interface, zwp_pointer_gestures_v1_interface.name))
    gestures =
        wl_registry_bind(registry, name, &zwp_pointer_gestures_v1_interface, 3);
  else if (!strcmp(interface, wl_data_device_manager_interface.name))
    manager =
        wl_registry_bind(registry, name, &wl_data_device_manager_interface, 3);
  else if (!strcmp(interface, wp_presentation_interface.name))
    presentation =
        wl_registry_bind(registry, name, &wp_presentation_interface, 1);
  else if (!strcmp(interface, wl_output_interface.name))
    output = wl_registry_bind(registry, name, &wl_output_interface, 4);
}

static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}

static const struct wl_registry_listener listener = {global, global_remove};

static int failed;
static void fail(const char *what) {
  fprintf(stderr, "FAILED: %s\n", what);
  failed = 1;
}

static void configure(void *data, struct xdg_surface *surface,
                      uint32_t serial) {
  (void)data;
  xdg_surface_ack_configure(surface, serial);
}

static const struct xdg_surface_listener surface_listener = {configure};

static struct xdg_surface *window(struct wl_display *display,
                                  struct wl_surface **surface) {
  *surface = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(base, *surface);
  xdg_surface_add_listener(xdg, &surface_listener, NULL);
  xdg_surface_get_toplevel(xdg);
  wl_surface_commit(*surface);
  wl_display_roundtrip(display);
  return xdg;
}

static struct wl_buffer *buffer(int fd, int width, int height) {
  struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, width * height * 4);
  return wl_shm_pool_create_buffer(pool, 0, width, height, width * 4,
                                   WL_SHM_FORMAT_ARGB8888);
}

/* Takes the memory away while the server draws from it. */
static void shrink(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("shrink", 0);
  if (fd < 0 || ftruncate(fd, 1080 * 2340 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 1080, 2340), 0, 0);
  wl_surface_commit(surface);
  wl_display_flush(display);
  if (ftruncate(fd, 0) < 0)
    return;
  for (int i = 0; i < 20 && wl_display_roundtrip(display) >= 0; i++) {
    wl_surface_damage(surface, 0, 0, 1080, 2340);
    wl_surface_commit(surface);
    usleep(10000);
  }
}

/* The same with the wl_buffer gone first: libwayland's error about the memory
 * has no object left to go to. */
static void shrink_gone(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("gone", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct wl_buffer *small = buffer(fd, 64, 64);
  wl_surface_attach(surface, small, 0, 0);
  wl_surface_commit(surface);
  wl_display_roundtrip(display);
  wl_buffer_destroy(small);
  wl_display_roundtrip(display);
  if (ftruncate(fd, 0) < 0)
    return;
  for (int i = 0; i < 20 && wl_display_roundtrip(display) >= 0; i++) {
    wl_surface_damage(surface, 0, 0, 64, 64);
    wl_surface_commit(surface);
    usleep(10000);
  }
}

/* Numbers at the edges of an int, and buffers that are gone before they are
 * shown. */
static void numbers(struct wl_display *display) {
  struct wl_surface *surface;
  struct xdg_surface *xdg = window(display, &surface);
  const int fd = memfd_create("numbers", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct wl_buffer *small = buffer(fd, 64, 64);
  xdg_surface_set_window_geometry(xdg, -2147483647, -2147483647, 2147483647,
                                  2147483647);
  wl_surface_damage(surface, -2147483647, 2147483647, 2147483647, 2147483647);
  wl_surface_damage_buffer(surface, 2147483647, -5, 2147483647, 2147483647);
  struct wl_region *region = wl_compositor_create_region(compositor);
  wl_region_add(region, 2147483647, 2147483647, 2147483647, 2147483647);
  wl_surface_set_input_region(surface, region);
  wl_surface_attach(surface, small, 0, 0);
  wl_surface_set_buffer_scale(surface, 100000);
  wl_surface_commit(surface);
  wl_buffer_destroy(small);
  wl_surface_commit(surface);
  wl_surface_destroy(surface); /* its window goes first, says the protocol */
  for (int i = 0; i < 10 && wl_display_roundtrip(display) >= 0; i++)
    usleep(10000);
}

/* Surfaces in surfaces in surfaces. */
static void nested(struct wl_display *display) {
  struct wl_surface *parent;
  window(display, &parent);
  for (int i = 0; i < 100000; i++) {
    struct wl_surface *child = wl_compositor_create_surface(compositor);
    wl_subcompositor_get_subsurface(subcompositor, child, parent);
    wl_surface_commit(parent);
    parent = child;
    if (i % 1000 == 0 && wl_display_roundtrip(display) < 0)
      return;
  }
  fail("100000 nested surfaces were accepted");
}

/* Popups that are each other's parent. */
static void popups(struct wl_display *display) {
  struct wl_surface *a = wl_compositor_create_surface(compositor),
                    *b = wl_compositor_create_surface(compositor);
  struct xdg_surface *xa = xdg_wm_base_get_xdg_surface(base, a),
                     *xb = xdg_wm_base_get_xdg_surface(base, b);
  struct xdg_positioner *p = xdg_wm_base_create_positioner(base);
  xdg_positioner_set_size(p, 10, 10);
  xdg_positioner_set_anchor_rect(p, 2147483647, -2147483647, 2147483647, 1);
  xdg_positioner_set_offset(p, -2147483647, 2147483647);
  xdg_surface_get_popup(xa, xb, p);
  xdg_surface_get_popup(xb, xa, p);
  wl_surface_commit(a);
  wl_surface_commit(b);
  wl_display_roundtrip(display);
}

/* Cursors that are gone while in use, that have children, and that are windows.
 * Somebody has to move the mouse meanwhile. */
static void cursors(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("cursors", 0);
  if (fd < 0 || ftruncate(fd, 1080 * 2340 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 1080, 2340), 0, 0);
  wl_surface_commit(surface);
  struct wl_pointer *pointer = wl_seat_get_pointer(seat);
  wl_seat_get_keyboard(seat);
  for (int i = 0; i < 50 && wl_display_roundtrip(display) >= 0; i++) {
    struct wl_surface *cursor = wl_compositor_create_surface(compositor),
                      *child = wl_compositor_create_surface(compositor);
    wl_subcompositor_get_subsurface(subcompositor, child, cursor);
    wl_surface_attach(cursor, buffer(fd, 64, 64), 0, 0);
    wl_surface_attach(child, buffer(fd, 64, 64), 0, 0);
    wl_surface_commit(child);
    wl_pointer_set_cursor(pointer, 0, cursor, 2147483647 * (i & 1), -i);
    wl_surface_commit(cursor);
    usleep(5000);
    wl_display_roundtrip(display);
    wl_surface_destroy(i & 2 ? child : cursor);
  }
  wl_pointer_set_cursor(pointer, 0, surface, 0, 0);
  if (wl_display_roundtrip(display) >= 0)
    fail("a window was accepted as a cursor");
}

#define XRGB8888 0x34325258

static void refused(struct wl_display *display, const char *what) {
  if (wl_display_roundtrip(display) >= 0)
    fail(what);
}

/* A file that says it is a GPU's memory. It could be cut short at any time. */
static void posing(struct wl_display *display) {
  const int fd = memfd_create("posing", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  zwp_linux_buffer_params_v1_add(params, fd, 0, 0, 64 * 4, 0, 0);
  zwp_linux_buffer_params_v1_create_immed(params, 64, 64, XRGB8888, 0);
  refused(display, "a file as a dma-buf");
}

/* The same, asked nicely, only has to hear a no. */
static void asking(struct wl_display *display) {
  const int fd = memfd_create("asking", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  zwp_linux_buffer_params_v1_add(params, fd, 0, 0, 64 * 4, 0, 0);
  zwp_linux_buffer_params_v1_create(params, 64, 64, XRGB8888, 0);
  if (wl_display_roundtrip(display) < 0)
    fail("asking for a buffer ended the client");
  zwp_linux_buffer_params_v1_create(params, 64, 64, XRGB8888, 0);
  refused(display, "asking twice");
}

static int real_dmabuf(void) {
  const int device = open("/dev/udmabuf", O_RDWR | O_CLOEXEC);
  const struct udmabuf_create args = {
      .memfd = (uint32_t)memfd_create("real", MFD_ALLOW_SEALING), .size = 4096};
  if (device < 0 || ftruncate((int)args.memfd, 4096) < 0 ||
      fcntl((int)args.memfd, F_ADD_SEALS, F_SEAL_SHRINK) < 0)
    return -1;
  return ioctl(device, UDMABUF_CREATE, &args);
}

static void real(struct wl_display *display, uint32_t plane, uint32_t offset,
                 uint32_t stride, int width, int height, uint32_t format,
                 const char *what) {
  const int fd = real_dmabuf();
  if (fd < 0)
    return; /* no /dev/udmabuf here */
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  zwp_linux_buffer_params_v1_add(params, fd, plane, offset, stride, 0, 0);
  zwp_linux_buffer_params_v1_create_immed(params, width, height, format, 0);
  refused(display, what);
}
static void tall(struct wl_display *display) {
  real(display, 0, 0, 128, 32, 33, XRGB8888, "a row too many");
}
static void wide(struct wl_display *display) {
  real(display, 0, 0, 124, 32, 32, XRGB8888, "a stride too small");
}
static void shifted(struct wl_display *display) {
  real(display, 0, 4294967292u, 128, 32, 32, XRGB8888, "an offset outside");
}
static void huge(struct wl_display *display) {
  real(display, 0, 0, 4294967292u, 2147483647, 2147483647, XRGB8888,
       "a huge size");
}
static void negative(struct wl_display *display) {
  real(display, 0, 0, 128, -32, -32, XRGB8888, "a negative size");
}
static void planes(struct wl_display *display) {
  real(display, 1, 0, 128, 32, 32, XRGB8888, "a second plane");
}
static void formats(struct wl_display *display) {
  real(display, 0, 0, 128, 32, 32, 0x3231564e, "a video format");
}
static void nothing_added(struct wl_display *display) {
  zwp_linux_buffer_params_v1_create_immed(
      zwp_linux_dmabuf_v1_create_params(dmabuf), 32, 32, XRGB8888, 0);
  refused(display, "a buffer of nothing");
}

/* Gone while it is on the screen. */
static void pulled(struct wl_display *display) {
  const int fd = real_dmabuf();
  if (fd < 0)
    return;
  struct wl_surface *surface;
  window(display, &surface);
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  zwp_linux_buffer_params_v1_add(params, fd, 0, 0, 128, 0, 0);
  struct wl_buffer *buffer =
      zwp_linux_buffer_params_v1_create_immed(params, 32, 32, XRGB8888, 0);
  wl_surface_attach(surface, buffer, 0, 0);
  wl_surface_commit(surface);
  wl_buffer_destroy(buffer);
  close(fd);
  for (int i = 0; i < 10; i++) {
    wl_surface_damage(surface, 0, 0, 32, 32);
    wl_surface_commit(surface);
    if (wl_display_roundtrip(display) < 0) {
      fail("a good dma-buf was refused");
      return;
    }
    usleep(10000);
  }
}

/* Stacks of the guest's GPU memory, which a panel that shows it puts on layers
 * of their own. */

/* A real 32x32 ARGB8888 dma-buf, or NULL where there is no /dev/udmabuf. */
static struct wl_buffer *real_buffer(void) {
  const int fd = real_dmabuf();
  if (fd < 0)
    return NULL;
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  zwp_linux_buffer_params_v1_add(params, fd, 0, 0, 128, 0, 0);
  struct wl_buffer *made = zwp_linux_buffer_params_v1_create_immed(
      params, 32, 32, 0x34325241 /* ARGB8888 */, 0);
  close(fd);
  return made;
}

/* A window of GPU memory with count more over it, at x, y from it. */
static struct wl_surface *stack(struct wl_display *display, int count,
                                struct wl_surface **subs,
                                struct wl_buffer **buffers, int x, int y) {
  struct wl_surface *surface;
  window(display, &surface);
  for (int i = 0; i < count; i++) {
    subs[i] = wl_compositor_create_surface(compositor);
    wl_subsurface_set_position(
        wl_subcompositor_get_subsurface(subcompositor, subs[i], surface),
        x * (i % 2 ? -1 : 1), y * (i % 2 ? -1 : 1));
    wl_surface_attach(subs[i], buffers[i], 0, 0);
    wl_surface_commit(subs[i]);
  }
  wl_surface_attach(surface, buffers[count], 0, 0);
  wl_surface_commit(surface);
  return surface;
}

static void frames(struct wl_display *display, struct wl_surface *surface,
                   int count, const char *what) {
  for (int i = 0; i < count; i++) {
    wl_surface_damage(surface, 0, 0, 32, 32);
    wl_surface_commit(surface);
    if (wl_display_roundtrip(display) < 0) {
      fail(what);
      return;
    }
  }
}

/* One more than show() takes, then as deep as one and back, frame by frame. */
static void deep(struct wl_display *display) {
  struct wl_surface *subs[MAX_SHOWN + 1];
  struct wl_buffer *buffers[MAX_SHOWN + 2];
  for (int i = 0; i < MAX_SHOWN + 2; i++)
    if (!(buffers[i] = real_buffer()))
      return;
  struct wl_surface *surface =
      stack(display, MAX_SHOWN + 1, subs, buffers, 3, 5);
  for (int i = 0; i < 300; i++) {
    for (int j = 0; j < MAX_SHOWN + 1; j++) {
      wl_surface_attach(subs[j], i % 2 ? NULL : buffers[j], 0, 0);
      wl_surface_commit(subs[j]);
    }
    wl_surface_commit(surface);
    if (i % 30 == 0 && wl_display_roundtrip(display) < 0) {
      fail("a stack that grows and shrinks ended us");
      return;
    }
  }
  frames(display, surface, 5, "a stack too deep ended us");
}

/* One buffer on two surfaces of a stack, then the surface and the buffer
 * gone while they may be shown. */
static void twice(struct wl_display *display) {
  struct wl_buffer *one = real_buffer();
  if (!one)
    return;
  struct wl_surface *sub;
  struct wl_buffer *buffers[] = {one, one};
  struct wl_surface *surface = stack(display, 1, &sub, buffers, 0, 0);
  frames(display, surface, 3, "a buffer on two layers ended us");
  wl_surface_destroy(sub);
  wl_buffer_destroy(one);
  frames(display, surface, 5, "a buffer on two layers, gone, ended us");
}

/* Far past the panel's edges, either way. */
static void far_layers(struct wl_display *display) {
  struct wl_surface *subs[2];
  struct wl_buffer *buffers[3];
  for (int i = 0; i < 3; i++)
    if (!(buffers[i] = real_buffer()))
      return;
  frames(display, stack(display, 2, subs, buffers, 1 << 20, 1 << 20), 10,
         "layers far off the panel ended us");
}

/* A viewport that cuts a pixel: render() takes 256ths, Android whole ones. */
static void cut_pixel(struct wl_display *display) {
  struct wl_surface *sub;
  struct wl_buffer *buffers[2] = {real_buffer(), real_buffer()};
  if (!buffers[0] || !buffers[1])
    return;
  struct wl_surface *surface = stack(display, 1, &sub, buffers, 0, 0);
  struct wp_viewport *view = wp_viewporter_get_viewport(viewporter, sub);
  wp_viewport_set_source(view, 1, 1, wl_fixed_from_int(8),
                         wl_fixed_from_int(8));
  wp_viewport_set_destination(view, 64, 64);
  wl_surface_commit(sub);
  frames(display, surface, 10, "a viewport cutting a pixel ended us");
}

/* The memory gone while it is a layer: the server holds what it needs. */
static void pulled_layer(struct wl_display *display) {
  struct wl_surface *sub;
  struct wl_buffer *buffers[2] = {real_buffer(), real_buffer()};
  if (!buffers[0] || !buffers[1])
    return;
  struct wl_surface *surface = stack(display, 1, &sub, buffers, 4, 4);
  frames(display, surface, 3, "a stack ended us");
  wl_buffer_destroy(buffers[0]);
  frames(display, surface, 10, "a layer's buffer gone ended us");
}

/* A stride of one byte for each pixel: libwayland lets that through, and the
 * server would read four times as far as the memory goes. */
static void narrow(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("narrow", 0);
  if (fd < 0 || ftruncate(fd, 4096) < 0)
    return;
  struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 4096);
  wl_surface_attach(
      surface,
      wl_shm_pool_create_buffer(pool, 0, 4096, 1, 4096, WL_SHM_FORMAT_XRGB8888),
      0, 0);
  wl_surface_commit(surface);
  refused(display, "a stride of one byte for each pixel");
}

/* Rows that begin between two pixels. */
static void uneven(struct wl_display *display, int offset, int stride,
                   const char *what) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("uneven", 0);
  if (fd < 0 || ftruncate(fd, 32768) < 0)
    return;
  wl_surface_attach(
      surface,
      wl_shm_pool_create_buffer(wl_shm_create_pool(shm, fd, 32768), offset, 64,
                                64, stride, WL_SHM_FORMAT_XRGB8888),
      0, 0);
  wl_surface_commit(surface);
  refused(display, what);
}
static void uneven_offset(struct wl_display *display) {
  uneven(display, 1, 256, "rows that begin a byte late");
}
static void uneven_stride(struct wl_display *display) {
  uneven(display, 0, 258, "a stride of half pixels");
}

/* A popup role, taken away and given again with another parent. The first
 * parent must not remember it. */
static void roles(struct wl_display *display) {
  struct wl_surface *a, *b, *c = wl_compositor_create_surface(compositor);
  struct xdg_surface *xa = window(display, &a), *xb = window(display, &b);
  struct xdg_surface *xc = xdg_wm_base_get_xdg_surface(base, c);
  struct xdg_positioner *p = xdg_wm_base_create_positioner(base);
  xdg_positioner_set_size(p, 10, 10);
  xdg_positioner_set_anchor_rect(p, 0, 0, 1, 1);
  xdg_popup_destroy(xdg_surface_get_popup(xc, xa, p));
  struct xdg_popup *popup = xdg_surface_get_popup(xc, xb, p);
  wl_display_roundtrip(display);
  xdg_popup_destroy(popup);
  xdg_surface_destroy(xc);
  wl_display_roundtrip(display);
  xdg_surface_destroy(xa);
  if (wl_display_roundtrip(display) < 0)
    fail("a second popup role ended the client");
}

/* Two chains that are each short enough, joined into one that is not. */
static void joined(struct wl_display *display) {
  struct wl_surface *root = NULL;
  for (int k = 0; k < 40; k++) {
    struct wl_surface *chain[20];
    for (int i = 0; i < 20; i++) {
      chain[i] = wl_compositor_create_surface(compositor);
      if (i > 0)
        wl_subcompositor_get_subsurface(subcompositor, chain[i], chain[i - 1]);
    }
    if (root)
      wl_subcompositor_get_subsurface(subcompositor, root, chain[19]);
    root = chain[0];
    if (wl_display_roundtrip(display) < 0)
      return;
  }
  fail("800 nested surfaces were accepted, joined from short chains");
}

static void joined_popups(struct wl_display *display) {
  struct xdg_positioner *p = xdg_wm_base_create_positioner(base);
  xdg_positioner_set_size(p, 1, 1);
  xdg_positioner_set_anchor_rect(p, 0, 0, 1, 1);
  struct xdg_surface *root = NULL;
  for (int k = 0; k < 40; k++) {
    struct xdg_surface *chain[20];
    for (int i = 0; i < 20; i++) {
      chain[i] = xdg_wm_base_get_xdg_surface(
          base, wl_compositor_create_surface(compositor));
      if (i > 0)
        xdg_surface_get_popup(chain[i], chain[i - 1], p);
    }
    if (root)
      xdg_surface_get_popup(root, chain[19], p);
    root = chain[0];
    if (wl_display_roundtrip(display) < 0)
      return;
  }
  fail("800 nested popups were accepted, joined from short chains");
}

/* A window that says it is as far away as a number goes, and a popup on it
 * with the largest of everything. The sums must still fit. */
static void far(struct wl_display *display) {
  struct wl_surface *surface;
  struct xdg_surface *xdg = window(display, &surface);
  const int fd = memfd_create("far", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  xdg_surface_set_window_geometry(xdg, -2147483647 - 1, -2147483647 - 1, 1, 1);
  wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(surface);
  wl_display_roundtrip(display);
  struct xdg_positioner *p = xdg_wm_base_create_positioner(base);
  xdg_positioner_set_size(p, 1 << 20, 1 << 20);
  xdg_positioner_set_anchor_rect(p, -(1 << 20), -(1 << 20), 0, 0);
  xdg_positioner_set_anchor(p, XDG_POSITIONER_ANCHOR_TOP_LEFT);
  xdg_positioner_set_gravity(p, XDG_POSITIONER_GRAVITY_TOP_LEFT);
  xdg_positioner_set_offset(p, -(1 << 20), -(1 << 20));
  xdg_surface_get_popup(xdg_wm_base_get_xdg_surface(
                            base, wl_compositor_create_surface(compositor)),
                        xdg, p);
  if (wl_display_roundtrip(display) < 0)
    fail("a far away popup ended the client");
}

/* A window of 64x64, not committed yet, with a viewport. */
static struct wp_viewport *viewed(struct wl_display *display,
                                  struct wl_surface **surface) {
  window(display, surface);
  const int fd = memfd_create("viewed", 0);
  if (fd >= 0 && ftruncate(fd, 64 * 64 * 4) == 0)
    wl_surface_attach(*surface, buffer(fd, 64, 64), 0, 0);
  return wp_viewporter_get_viewport(viewporter, *surface);
}

static void source(struct wl_display *display, double x, double y, double w,
                   double h, const char *what) {
  struct wl_surface *surface;
  wp_viewport_set_source(viewed(display, &surface), wl_fixed_from_double(x),
                         wl_fixed_from_double(y), wl_fixed_from_double(w),
                         wl_fixed_from_double(h));
  wl_surface_commit(surface);
  refused(display, what);
}
static void minus_source(struct wl_display *display) {
  source(display, -2, 0, 10, 10, "a source at -2");
}
static void empty_source(struct wl_display *display) {
  source(display, 0, 0, 0, 10, "a source 0 wide");
}
static void half_unset(struct wl_display *display) {
  source(display, -1, -1, -1, 10, "a source unset in part");
}
static void half_pixels(struct wl_display *display) {
  source(display, 0, 0, 10.5, 10, "a source of half pixels, no destination");
}
static void far_source(struct wl_display *display) {
  source(display, 8388607, 8388607, 8388607, 8388607, "a source far outside");
}

static void destination(struct wl_display *display, int width, int height,
                        const char *what) {
  struct wl_surface *surface;
  wp_viewport_set_destination(viewed(display, &surface), width, height);
  wl_surface_commit(surface);
  refused(display, what);
}
static void empty_dest(struct wl_display *display) {
  destination(display, 0, 10, "a destination 0 wide");
}
static void minus_dest(struct wl_display *display) {
  destination(display, -1, 10, "a destination unset in part");
}

/* A scale so large that the buffer has no whole unit left. */
static void huge_scale(struct wl_display *display) {
  struct wl_surface *surface;
  wp_viewport_set_source(viewed(display, &surface), 0, 0, wl_fixed_from_int(1),
                         wl_fixed_from_int(1));
  wl_surface_set_buffer_scale(surface, 2147483647);
  wl_surface_commit(surface);
  refused(display, "a source outside a buffer at a huge scale");
}

/* Within the buffer at first, then a smaller buffer comes through a synced
 * subsurface: the cached commit has to be checked against that one. */
static void cached_out(struct wl_display *display) {
  struct wl_surface *parent, *child = wl_compositor_create_surface(compositor);
  window(display, &parent);
  wl_subcompositor_get_subsurface(subcompositor, child, parent);
  const int fd = memfd_create("cached", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct wp_viewport *view = wp_viewporter_get_viewport(viewporter, child);
  wl_surface_attach(child, buffer(fd, 64, 64), 0, 0);
  wp_viewport_set_source(view, 0, 0, wl_fixed_from_int(64),
                         wl_fixed_from_int(64));
  wl_surface_commit(child);
  wl_surface_attach(child, buffer(fd, 8, 8), 0, 0);
  wl_surface_commit(child);
  refused(display, "a cached buffer smaller than the source");
}

/* A buffer left waiting in a subsurface that is destroyed. When the surface is
 * a subsurface again, its viewport is checked against the buffer that came
 * after, so the old one must not come back under it. */
static void cached_back(struct wl_display *display) {
  struct wl_surface *parent, *child = wl_compositor_create_surface(compositor);
  window(display, &parent);
  const int fd = memfd_create("back", 0);
  if (fd < 0 || ftruncate(fd, 1080 * 2340 * 4) < 0)
    return;
  wl_surface_attach(parent, buffer(fd, 1080, 2340), 0, 0);
  struct wl_subsurface *sub =
      wl_subcompositor_get_subsurface(subcompositor, child, parent);
  wl_surface_attach(child,
                    wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(
                        pixels, 0, 0, 0, 0xffffffff),
                    0, 0);
  wl_surface_commit(child);
  wl_subsurface_destroy(sub);
  wl_surface_attach(child, buffer(fd, 1080, 2340), 0, 0);
  wp_viewport_set_source(wp_viewporter_get_viewport(viewporter, child), 0, 0,
                         wl_fixed_from_int(1080), wl_fixed_from_int(2340));
  wl_surface_commit(child);
  wl_subcompositor_get_subsurface(subcompositor, child, parent);
  wl_surface_commit(child);
  wl_surface_commit(parent);
  for (int i = 0; i < 5; i++) {
    if (wl_display_roundtrip(display) < 0) {
      fail("a surface that is a subsurface again ended the client");
      return;
    }
    usleep(10000);
  }
}

/* How long the server takes to answer, in seconds. */
static double answered(struct wl_display *display) {
  struct timespec from, to;
  clock_gettime(CLOCK_MONOTONIC, &from);
  for (int i = 0; i < 2; i++) {
    if (wl_display_roundtrip(display) < 0)
      fail("many surfaces ended the client");
    usleep(50000); /* the frame may wait for the panel's next refresh */
  }
  clock_gettime(CLOCK_MONOTONIC, &to);
  return (double)(to.tv_sec - from.tv_sec) +
         (double)(to.tv_nsec - from.tv_nsec) / 1e9;
}

/* So many surfaces in a window that a commit of it, or a picture of them, would
 * hold the server for seconds. */
static void layered(struct wl_display *display, int count, int width,
                    int height, const char *what) {
  struct wl_surface *surface, **subs = calloc((size_t)count, sizeof(*subs));
  window(display, &surface);
  const int fd = memfd_create("layered", 0);
  if (!subs || fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(surface);
  struct wl_buffer *glass =
      wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(pixels, 0, 0, 0,
                                                               0x7fffffff);
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < count; i++) {
      if (round == 0) {
        subs[i] = wl_compositor_create_surface(compositor);
        wl_subcompositor_get_subsurface(subcompositor, subs[i], surface);
        wl_surface_attach(subs[i], glass, 0, 0);
        wp_viewport_set_destination(
            wp_viewporter_get_viewport(viewporter, subs[i]), width, height);
      }
      wl_surface_damage_buffer(subs[i], 0, 0, 1, 1);
      wl_surface_commit(subs[i]);
      if (i % 200 == 0)
        wl_display_roundtrip(display);
    }
    wl_surface_commit(surface);
    if (answered(display) > 5)
      fail(what);
  }
  free(subs);
}
static void many(struct wl_display *display) {
  layered(display, 20000, 1, 1, "20000 surfaces held the server");
}
static void see_through(struct wl_display *display) {
  layered(display, 4000, 1080, 2340, "4000 see-through layers held the server");
}

/* What the server has in memory, in MB. */
static long server_mb(struct wl_display *display) {
  struct ucred server;
  socklen_t size = sizeof(server);
  char path[64];
  long all, resident = 0;
  if (getsockopt(wl_display_get_fd(display), SOL_SOCKET, SO_PEERCRED, &server,
                 &size) < 0)
    return 0;
  snprintf(path, sizeof(path), "/proc/%d/statm", (int)server.pid);
  FILE *file = fopen(path, "re");
  if (file && fscanf(file, "%ld %ld", &all, &resident) != 2)
    resident = 0;
  if (file)
    fclose(file);
  return resident * (sysconf(_SC_PAGESIZE) / 1024) / 1024;
}

/* A region of 50,000 rectangles, set on 200 surfaces. */
static void shredded(struct wl_display *display) {
  const long before = server_mb(display);
  struct wl_region *region = wl_compositor_create_region(compositor);
  for (int i = 0; i < 50000; i++) {
    i % 3 ? wl_region_add(region, i, i, 1, 1)
          : wl_region_subtract(region, i, i, 1, 1);
    if (i % 100 == 0)
      wl_display_roundtrip(display);
  }
  for (int i = 0; i < 200; i++) {
    struct wl_surface *surface = wl_compositor_create_surface(compositor);
    wl_surface_set_input_region(surface, region);
    wl_surface_commit(surface);
  }
  if (wl_display_roundtrip(display) < 0)
    fail("a region of many rectangles ended the client");
  if (server_mb(display) - before > 100)
    fail("a region of many rectangles filled the server's memory");
}

static void given_back(void *data, struct wl_buffer *which) {
  (void)which;
  ++*(int *)data;
}
static const struct wl_buffer_listener back_listener = {given_back};

/* A buffer that is attached again before its release comes: it is given back
 * once, when the last of its attaches is over, and not while it is shown. */
static void attached_again(struct wl_display *display) {
  struct wl_surface *parent, *child = wl_compositor_create_surface(compositor);
  window(display, &parent);
  wl_subcompositor_get_subsurface(subcompositor, child, parent);
  const int fd = memfd_create("again", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct wl_buffer *a = buffer(fd, 64, 64), *b = buffer(fd, 64, 64);
  int back = 0;
  wl_buffer_add_listener(a, &back_listener, &back);
  wl_surface_attach(parent, buffer(fd, 64, 64), 0, 0);
  struct wl_buffer *order[] = {a, a, b};
  for (int i = 0; i < 3; i++) {
    wl_surface_attach(child, order[i], 0, 0);
    wl_surface_commit(child);
    if (i == 0)
      wl_surface_commit(parent);
  }
  wl_display_roundtrip(display);
  if (back)
    fail("a buffer was given back while its surface shows it");
  wl_surface_commit(parent);
  wl_display_roundtrip(display);
  if (back != 1)
    fail("a buffer attached twice was not given back once");
}

/* The same on a panel that has the memory itself, and the second attach is
 * replaced before it is shown. */
static void shown_again(struct wl_display *display) {
  struct wl_surface *surface;
  struct wl_buffer *gpu[] = {real_buffer(), real_buffer(), real_buffer()};
  if (!gpu[0] || !gpu[1] || !gpu[2])
    return;
  window(display, &surface);
  int back = 0;
  wl_buffer_add_listener(gpu[0], &back_listener, &back);
  struct wl_buffer *shown[] = {gpu[0], gpu[0], gpu[1], gpu[2]};
  for (int i = 0; i < 4; i++) {
    wl_surface_attach(surface, shown[i], 0, 0);
    wl_surface_damage(surface, 0, 0, 32, 32);
    wl_surface_commit(surface);
    for (int j = 0; j < 10 && i != 1; j++) {
      wl_display_roundtrip(display);
      usleep(10000);
    }
  }
  if (back != 1)
    fail("a GPU's buffer attached twice was not given back once");
}

static void told(void *data, struct wl_callback *callback, uint32_t time) {
  (void)callback, (void)time;
  *(int *)data = 1;
}
static const struct wl_callback_listener told_listener = {told};

/* A desynced surface in a synced one waits for its parent. Once that is not
 * synced any more there is nothing to wait for, and it is told to draw. */
static void unsynced_below(struct wl_display *display) {
  struct wl_surface *window_surface,
      *middle = wl_compositor_create_surface(compositor),
      *inner = wl_compositor_create_surface(compositor);
  window(display, &window_surface);
  const int fd = memfd_create("unsynced", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  wl_surface_attach(window_surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(window_surface);
  struct wl_subsurface *sub =
      wl_subcompositor_get_subsurface(subcompositor, middle, window_surface);
  wl_subsurface_set_desync(
      wl_subcompositor_get_subsurface(subcompositor, inner, middle));
  int drawn = 0;
  wl_callback_add_listener(wl_surface_frame(inner), &told_listener, &drawn);
  wl_surface_commit(inner);
  wl_subsurface_set_desync(sub);
  for (int i = 0; i < 20 && !drawn; i++) {
    if (wl_display_roundtrip(display) < 0)
      break;
    usleep(10000);
  }
  if (!drawn)
    fail("a surface waits for a parent that is not synced any more");
}

static void two_views(struct wl_display *display) {
  struct wl_surface *surface;
  viewed(display, &surface);
  wp_viewporter_get_viewport(viewporter, surface);
  refused(display, "a second viewport");
}

/* One whose surface is gone is destroyed late, then a surface asks twice. */
static void two_scales(struct wl_display *display) {
  struct wl_surface *surface = wl_compositor_create_surface(compositor);
  struct wp_fractional_scale_v1 *scale =
      wp_fractional_scale_manager_v1_get_fractional_scale(fractional, surface);
  wl_surface_destroy(surface);
  wp_fractional_scale_v1_destroy(scale);
  surface = wl_compositor_create_surface(compositor);
  scale =
      wp_fractional_scale_manager_v1_get_fractional_scale(fractional, surface);
  wp_fractional_scale_v1_destroy(scale);
  wp_fractional_scale_manager_v1_get_fractional_scale(fractional, surface);
  if (wl_display_roundtrip(display) < 0)
    fail("a fractional scale could not be asked for again");
  wp_fractional_scale_manager_v1_get_fractional_scale(fractional, surface);
  refused(display, "a second fractional scale");
}

/* Its surface is gone. Destroying it is fine, using it is not. */
static void orphan(struct wl_display *display) {
  struct wl_surface *surface;
  struct wp_viewport *view = viewed(display, &surface);
  wl_surface_destroy(surface);
  wp_viewport_destroy(view);
  if (wl_display_roundtrip(display) < 0)
    fail("an orphaned viewport could not be destroyed");
  view = viewed(display, &surface);
  wl_surface_destroy(surface);
  wp_viewport_set_destination(view, 10, 10);
  refused(display, "an orphaned viewport was used");
}

/* The largest of everything that is allowed, on a window and on a cursor at a
 * huge scale, while the mouse moves. */
static void stretched(struct wl_display *display) {
  struct wl_surface *surface;
  struct wp_viewport *view = viewed(display, &surface);
  wp_viewport_set_source(view, wl_fixed_from_double(63.99609375), 0, 1, 1);
  wp_viewport_set_destination(view, 2147483647, 2147483647);
  wl_surface_commit(surface);
  struct wl_surface *cursor = wl_compositor_create_surface(compositor);
  const int fd = memfd_create("stretched", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  wl_surface_attach(cursor, buffer(fd, 64, 64), 0, 0);
  wl_surface_set_buffer_scale(cursor, 2147483647);
  wp_viewport_set_destination(wp_viewporter_get_viewport(viewporter, cursor),
                              2147483647, 2147483647);
  wl_surface_commit(cursor);
  struct wl_pointer *pointer = wl_seat_get_pointer(seat);
  for (int i = 0; i < 20; i++) {
    if (wl_display_roundtrip(display) < 0) {
      fail("allowed sizes ended the client");
      return;
    }
    wl_pointer_set_cursor(pointer, 0, cursor, i, -i);
    wp_viewport_set_destination(view, 2147483647 - i, 2147483647);
    wl_surface_damage(surface, 0, 0, 2147483647, 2147483647);
    wl_surface_commit(surface);
    usleep(10000);
  }
}

/* Colours that are not premultiplied, or nothing, or everything; one pixel as
 * a window, stretched, as a cursor, and gone while it is shown. None of it is
 * wrong enough to end the client. */
static void odd_pixels(struct wl_display *display) {
  static const uint32_t colours[][4] = {
      {0xffffffff, 0xffffffff, 0xffffffff, 0},
      {0, 0, 0, 0},
      {0xffffffff, 0xffffffff, 0xffffffff, 0xffffffff},
      {1, 0x7fffffff, 0x80000000, 0x00ffffff}};
  struct wl_surface *surface;
  struct wp_viewport *view = viewed(display, &surface);
  struct wl_pointer *pointer = wl_seat_get_pointer(seat);
  for (int i = 0; i < 20; i++) {
    const uint32_t *c = colours[i % 4];
    struct wl_buffer *pixel =
        wp_single_pixel_buffer_manager_v1_create_u32_rgba_buffer(
            pixels, c[0], c[1], c[2], c[3]);
    wl_surface_attach(surface, pixel, 0, 0);
    wp_viewport_set_destination(view, i & 1 ? 2147483647 : -1, i & 1 ? 1 : -1);
    wl_surface_damage(surface, 0, 0, 2147483647, 2147483647);
    wl_surface_commit(surface);
    struct wl_surface *cursor = wl_compositor_create_surface(compositor);
    wl_surface_attach(cursor, pixel, 0, 0);
    wl_surface_commit(cursor);
    wl_pointer_set_cursor(pointer, 0, cursor, 0, 0);
    if (i % 3 == 0)
      wl_buffer_destroy(pixel);
    if (i == 19) /* its buffers stay */
      wp_single_pixel_buffer_manager_v1_destroy(pixels);
    if (wl_display_roundtrip(display) < 0) {
      fail("single pixels ended the client");
      return;
    }
    usleep(10000);
  }
}

static void locked_on(void *data, struct zwp_locked_pointer_v1 *locked) {
  (void)data;
  (void)locked;
  fail("a lock was turned on or off");
}
static const struct zwp_locked_pointer_v1_listener locked_listener = {
    locked_on, locked_on};
static void confined_on(void *data, struct zwp_confined_pointer_v1 *confined) {
  (void)data;
  (void)confined;
  fail("a confinement was turned on or off");
}
static const struct zwp_confined_pointer_v1_listener confined_listener = {
    confined_on, confined_on};

/* Locks and confinements: one at a time on a surface, never turned on, and
 * still fine to use after their surface and pointer are gone. */
static void constrained(struct wl_display *display) {
  struct wl_surface *surface = wl_compositor_create_surface(compositor),
                    *other = wl_compositor_create_surface(compositor);
  struct wl_pointer *pointer = wl_seat_get_pointer(seat);
  struct wl_region *region = wl_compositor_create_region(compositor);
  wl_region_add(region, -2147483647, -2147483647, 2147483647, 2147483647);
  struct zwp_locked_pointer_v1 *locked =
      zwp_pointer_constraints_v1_lock_pointer(constraints, surface, pointer,
                                              region, 7 /* no such lifetime */);
  zwp_locked_pointer_v1_add_listener(locked, &locked_listener, NULL);
  zwp_locked_pointer_v1_set_cursor_position_hint(locked, -2147483647 - 1,
                                                 2147483647);
  zwp_locked_pointer_v1_set_region(locked, region);
  zwp_locked_pointer_v1_destroy(locked);
  struct zwp_confined_pointer_v1 *confined =
      zwp_pointer_constraints_v1_confine_pointer(
          constraints, surface, pointer, NULL,
          ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
  zwp_confined_pointer_v1_add_listener(confined, &confined_listener, NULL);
  wl_region_destroy(region);
  zwp_confined_pointer_v1_set_region(confined, NULL);
  locked = zwp_pointer_constraints_v1_lock_pointer(
      constraints, other, pointer, NULL,
      ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_ONESHOT);
  wl_surface_destroy(other);
  wl_pointer_release(pointer);
  zwp_locked_pointer_v1_set_region(locked, NULL);
  zwp_locked_pointer_v1_set_cursor_position_hint(locked, 0, 0);
  zwp_locked_pointer_v1_destroy(locked);
  for (int i = 0; i < 10; i++) {
    if (wl_display_roundtrip(display) < 0) {
      fail("a lock or confinement was refused");
      return;
    }
    usleep(10000);
  }
  zwp_pointer_constraints_v1_lock_pointer(
      constraints, surface, wl_seat_get_pointer(seat), NULL,
      ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
  const struct wl_interface *interface;
  uint32_t id;
  if (wl_display_roundtrip(display) >= 0 ||
      wl_display_get_protocol_error(display, &interface, &id) !=
          ZWP_POINTER_CONSTRAINTS_V1_ERROR_ALREADY_CONSTRAINED)
    fail("a second constraint on a surface");
}

/* Gestures: a crowd of objects that outlive their pointer and their manager,
 * and go in another order than they came. */
static void gestured(struct wl_display *display) {
  struct wl_pointer *pointer = wl_seat_get_pointer(seat);
  struct zwp_pointer_gesture_swipe_v1 *swipes[200];
  struct zwp_pointer_gesture_pinch_v1 *pinches[200];
  struct zwp_pointer_gesture_hold_v1 *holds[200];
  for (int i = 0; i < 200; i++) {
    swipes[i] = zwp_pointer_gestures_v1_get_swipe_gesture(gestures, pointer);
    pinches[i] = zwp_pointer_gestures_v1_get_pinch_gesture(gestures, pointer);
    holds[i] = zwp_pointer_gestures_v1_get_hold_gesture(gestures, pointer);
  }
  wl_pointer_release(pointer);
  zwp_pointer_gestures_v1_release(gestures);
  if (wl_display_roundtrip(display) < 0)
    fail("gesture objects whose pointer and manager went were refused");
  for (int i = 0; i < 200; i += 2) { /* the others go with the client */
    zwp_pointer_gesture_hold_v1_destroy(holds[i]);
    zwp_pointer_gesture_swipe_v1_destroy(swipes[199 - i]);
    zwp_pointer_gesture_pinch_v1_destroy(pinches[i]);
  }
  if (wl_display_roundtrip(display) < 0)
    fail("destroying gesture objects was refused");
}

/* The clipboard. An attack shows a window first, so it has the keyboard and is
 * offered its own selection. */
static const char *socket_path;
static int offers, longest, sends, cancels, heard;
static struct wl_data_offer *selected;

static void offered(void *data, struct wl_data_offer *offer, const char *mime) {
  (void)data;
  (void)offer;
  offers++;
  if ((int)strlen(mime) > longest)
    longest = (int)strlen(mime);
}
static const struct wl_data_offer_listener offer_listener = {.offer = offered};

static void data_offer(void *data, struct wl_data_device *device,
                       struct wl_data_offer *offer) {
  (void)data;
  (void)device;
  offers = longest = 0;
  heard++;
  wl_data_offer_add_listener(offer, &offer_listener, NULL);
}
static void selection(void *data, struct wl_data_device *device,
                      struct wl_data_offer *offer) {
  (void)data;
  (void)device;
  selected = offer; /* the old ones stay, to be used when they are stale */
}
static const struct wl_data_device_listener device_listener = {
    .data_offer = data_offer, .selection = selection};

static void target(void *data, struct wl_data_source *source,
                   const char *mime) {
  (void)data;
  (void)source;
  (void)mime;
}
static void send_data(void *data, struct wl_data_source *source,
                      const char *mime, int fd) {
  (void)data;
  (void)source;
  (void)mime;
  sends++;
  close(fd); /* a write could raise SIGPIPE: the reader may be gone */
}
static void cancelled(void *data, struct wl_data_source *source) {
  (void)data;
  (void)source;
  cancels++;
}
static const struct wl_data_source_listener source_listener = {
    .target = target, .send = send_data, .cancelled = cancelled};

/* A window on top, and a data device. */
static struct wl_data_device *focused(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("focused", 0);
  if (fd >= 0 && ftruncate(fd, 64 * 64 * 4) == 0)
    wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(surface);
  struct wl_data_device *device =
      wl_data_device_manager_get_data_device(manager, seat);
  wl_data_device_add_listener(device, &device_listener, NULL);
  selected = NULL;
  wl_display_roundtrip(display);
  sends = cancels = 0;
  return device;
}

static struct wl_data_source *data_source(const char *mime) {
  struct wl_data_source *source =
      wl_data_device_manager_create_data_source(manager);
  wl_data_source_add_listener(source, &source_listener, NULL);
  if (mime)
    wl_data_source_offer(source, mime);
  return source;
}

/* What came through a pipe whose writing end went to a receive: 0 when it was
 * closed with nothing in it. -1 when it is still open somewhere. */
static int pasted(struct wl_display *display, int fds[2]) {
  close(fds[1]);
  wl_display_roundtrip(display);
  char got[8];
  const int n = fcntl(fds[0], F_SETFL, O_NONBLOCK) < 0
                    ? -1
                    : (int)read(fds[0], got, sizeof(got));
  close(fds[0]);
  return n;
}

/* Mime types too long and too many: the paste sees the ones that fit. */
static void mimes(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  struct wl_data_source *source = data_source(NULL);
  char mime[2000];
  memset(mime, 'x', sizeof(mime) - 1);
  mime[sizeof(mime) - 1] = 0;
  wl_data_source_offer(source, mime);
  wl_data_source_offer(source, "");
  for (int i = 0; i < 200; i++) {
    snprintf(mime, sizeof(mime), "text/plain;n=%d", i);
    wl_data_source_offer(source, mime);
  }
  wl_data_device_set_selection(device, source, 0);
  if (wl_display_roundtrip(display) < 0) {
    fail("many mime types ended the client");
    return;
  }
  if (!selected || offers != 64 || longest > 255)
    fail("the paste was offered all the types, or none");
  int fds[2];
  if (!selected || pipe(fds) < 0)
    return;
  memset(mime, 'x', sizeof(mime) - 1);
  wl_data_offer_receive(selected, mime, fds[1]);
  if (pasted(display, fds) != 0 || sends)
    fail("a paste of a type never offered reached the source");
}

/* Many data devices: with as many windows, one offer for each at each change of
 * the keyboard's window ended the server when the client left. */
static void crowd(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  for (int i = 0; i < 200; i++)
    wl_data_device_add_listener(
        wl_data_device_manager_get_data_device(manager, seat), &device_listener,
        NULL);
  heard = 0;
  wl_data_device_set_selection(device, data_source("text/plain"), 0);
  if (wl_display_roundtrip(display) < 0 || !selected || heard > 20)
    fail("a selection was offered to all of a client's devices, or to none");
}

static void reused(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  struct wl_data_source *source = data_source("text/plain");
  wl_data_device_set_selection(device, source, 0);
  wl_data_device_set_selection(device, NULL, 0);
  wl_data_device_set_selection(device, source, 0);
  const struct wl_interface *interface;
  uint32_t id;
  if (wl_display_roundtrip(display) >= 0 ||
      wl_display_get_protocol_error(display, &interface, &id) !=
          WL_DATA_DEVICE_ERROR_USED_SOURCE)
    fail("a source was the selection twice");
}

/* Offers of a selection that was replaced, cleared, or whose source is gone
 * get nothing, and their pipe is closed. */
static void stale(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  struct wl_data_offer *old[3];
  struct wl_data_source *source = data_source("text/plain");
  wl_data_device_set_selection(device, source, 0);
  wl_display_roundtrip(display);
  old[0] = selected;
  wl_data_device_set_selection(device, data_source("text/plain"), 0);
  wl_display_roundtrip(display);
  old[1] = selected;
  wl_data_device_set_selection(device, NULL, 0);
  wl_display_roundtrip(display);
  wl_data_device_set_selection(device, source = data_source("text/plain"), 0);
  wl_display_roundtrip(display);
  old[2] = selected;
  wl_data_source_destroy(source);
  for (int i = 0; i < 3; i++) {
    int fds[2];
    if (!old[i] || pipe(fds) < 0) {
      fail("a selection was not offered");
      return;
    }
    wl_data_offer_accept(old[i], 0, i ? "text/plain" : NULL);
    wl_data_offer_receive(old[i], "text/plain", fds[1]);
    if (pasted(display, fds) != 0)
      fail("a stale offer's pipe was kept open, or written to");
  }
  if (sends || cancels != 2 || selected)
    fail("a stale offer reached its source, or a selection did not end");
}

/* Drag and drop is not here: the source is cancelled, and used up. */
static void dragged(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  struct wl_surface *origin = wl_compositor_create_surface(compositor),
                    *icon = wl_compositor_create_surface(compositor);
  wl_data_device_start_drag(device, NULL, origin, icon, 0);
  struct wl_data_source *source = data_source("text/plain");
  wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
  wl_data_device_start_drag(device, source, origin, icon, 0);
  wl_surface_destroy(icon);
  if (wl_display_roundtrip(display) < 0 || cancels != 1) {
    fail("a drag was not cancelled");
    return;
  }
  wl_data_device_start_drag(device, source, origin, NULL, 0);
  refused(display, "a source was dragged twice");
}

static void drag_selection(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  struct wl_data_source *source = data_source("text/plain");
  wl_data_source_set_actions(source, WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE);
  wl_data_device_set_selection(device, source, 0);
  refused(display, "a drag source as the selection");
}

static void actions(struct wl_display *display) {
  wl_data_source_set_actions(data_source(NULL), 0xffffffff);
  refused(display, "unknown drag actions");
}

static void actions_twice(struct wl_display *display) {
  struct wl_data_source *source = data_source(NULL);
  wl_data_source_set_actions(source, 0);
  wl_data_source_set_actions(source, 0);
  refused(display, "drag actions set twice");
}

static void finished(struct wl_display *display) {
  wl_data_device_set_selection(focused(display), data_source("text/plain"), 0);
  wl_display_roundtrip(display);
  if (!selected) {
    fail("a selection was not offered");
    return;
  }
  wl_data_offer_finish(selected);
  refused(display, "finish on a selection");
}

static void offer_actions(struct wl_display *display) {
  wl_data_device_set_selection(focused(display), data_source("text/plain"), 0);
  wl_display_roundtrip(display);
  if (!selected) {
    fail("a selection was not offered");
    return;
  }
  wl_data_offer_set_actions(selected, 1, 1);
  refused(display, "drag actions on a selection");
}

/* Gone in odd orders: the source while it is the selection, the device before
 * its offer, the seat before the device. */
static void odd_order(struct wl_display *display) {
  struct wl_data_device *device = focused(display);
  struct wl_data_source *source = data_source("text/plain");
  wl_data_device_set_selection(device, source, 0);
  wl_data_source_destroy(source);
  wl_data_device_set_selection(device, source = data_source("text/plain"), 0);
  wl_display_roundtrip(display);
  struct wl_data_offer *offer = selected;
  wl_data_device_release(device);
  wl_data_source_destroy(source);
  device = wl_data_device_manager_get_data_device(manager, seat);
  wl_data_device_add_listener(device, &device_listener, NULL);
  wl_seat_release(seat);
  wl_data_device_set_selection(device, data_source("text/plain"), 0);
  for (int i = 0; i < 5; i++) {
    if (wl_display_roundtrip(display) < 0) {
      fail("destroying the clipboard in odd orders ended the client");
      return;
    }
  }
  if (offer)
    wl_data_offer_destroy(offer);
  wl_data_device_release(device);
  if (wl_display_roundtrip(display) < 0 || !selected)
    fail("a selection was lost with a seat, or a device could not go");
}

/* Half a megabyte of answers before it reads the first: a desktop that is busy
 * gets as much from a mouse, and must not be ended for it. */
static void reads_late(struct wl_display *display) {
  for (int i = 0; i < 20000; i++) {
    wl_callback_destroy(wl_display_sync(display));
    while (i % 100 == 0 && wl_display_flush(display) < 0 && errno == EAGAIN)
      usleep(1000);
  }
  usleep(100000);
  if (wl_display_roundtrip(display) < 0)
    fail("a client that read late was ended");
}

/* Everything a window can ask for, with numbers at the edges, before it is
 * configured, while it is shown and after its surface is gone. */
static void asked(struct xdg_toplevel *top, struct xdg_toplevel *parent) {
  static char title[4000];
  memset(title, 'x', sizeof(title) - 1);
  xdg_toplevel_set_parent(top, parent);
  xdg_toplevel_set_title(top, title);
  xdg_toplevel_set_app_id(top, "");
  xdg_toplevel_show_window_menu(top, seat, 7, -2147483647, 2147483647);
  xdg_toplevel_move(top, seat, 4294967295u);
  xdg_toplevel_resize(top, seat, 0, XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT);
  xdg_toplevel_set_max_size(top, 2147483647, 1);
  xdg_toplevel_set_min_size(top, 2147483647, 2147483647);
  xdg_toplevel_set_maximized(top);
  xdg_toplevel_unset_maximized(top);
  xdg_toplevel_set_fullscreen(top, output);
  xdg_toplevel_unset_fullscreen(top);
  xdg_toplevel_set_minimized(top);
}
static void window_asks(struct wl_display *display) {
  struct wl_surface *surface = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(base, surface);
  struct xdg_toplevel *top = xdg_surface_get_toplevel(xdg);
  xdg_surface_add_listener(xdg, &surface_listener, NULL);
  asked(top, top);
  wl_surface_commit(surface);
  wl_display_roundtrip(display);
  const int fd = memfd_create("asks", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(surface);
  for (int i = 0; i < 50; i++)
    asked(top, i % 2 ? top : NULL);
  if (wl_display_roundtrip(display) < 0)
    fail("what a window may ask for ended the client");
  wl_surface_destroy(surface);
  asked(top, NULL);
  xdg_toplevel_destroy(top);
  xdg_surface_destroy(xdg);
  wl_output_release(output);
  xdg_wm_base_pong(base, 12345);
  if (wl_display_roundtrip(display) < 0)
    fail("asking for a window whose surface is gone ended the client");
}

/* A popup moved again and again by a positioner with every number set, while
 * it is shown, after its parent and after its own surface are gone. */
static void repositioned(struct wl_display *display) {
  struct wl_surface *surface, *small = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = window(display, &surface);
  const int fd = memfd_create("moved", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(surface);
  struct xdg_positioner *p = xdg_wm_base_create_positioner(base);
  xdg_positioner_set_size(p, 1 << 20, 1);
  xdg_positioner_set_anchor_rect(p, 2147483647, -2147483647, 2147483647, 1);
  xdg_positioner_set_constraint_adjustment(p, 4294967295u);
  xdg_positioner_set_reactive(p);
  xdg_positioner_set_parent_size(p, -2147483647, 2147483647);
  xdg_positioner_set_parent_configure(p, 4294967295u);
  struct xdg_surface *xp = xdg_wm_base_get_xdg_surface(base, small);
  xdg_surface_add_listener(xp, &surface_listener, NULL);
  struct xdg_popup *popup = xdg_surface_get_popup(xp, xdg, p);
  xdg_popup_grab(popup, seat, 0);
  xdg_popup_reposition(popup, p, 0);
  wl_surface_commit(small);
  wl_display_roundtrip(display);
  wl_surface_attach(small, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(small);
  for (int i = 0; i < 50; i++) {
    xdg_positioner_set_offset(p, i % 2 ? 2147483647 : -2147483647, i);
    xdg_popup_reposition(popup, p, (uint32_t)i);
    if (i == 20)
      wl_surface_destroy(surface);
    if (i == 40)
      wl_surface_destroy(small);
    if (i % 10 == 0 && wl_display_roundtrip(display) < 0) {
      fail("moving a popup ended the client");
      return;
    }
  }
  xdg_positioner_destroy(p);
  xdg_popup_reposition(popup, xdg_wm_base_create_positioner(base), 0);
  if (wl_display_roundtrip(display) < 0)
    fail("moving a popup whose surface is gone ended the client");
}

/* Subsurfaces put above and below each other and their parent, at places at
 * the edges of an int, synced and not, and used after either is gone. */
static void restacked(struct wl_display *display) {
  struct wl_surface *parent, *s[8];
  struct wl_subsurface *sub[8];
  window(display, &parent);
  const int fd = memfd_create("restacked", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  for (int i = 0; i < 8; i++) {
    s[i] = wl_compositor_create_surface(compositor);
    sub[i] = wl_subcompositor_get_subsurface(subcompositor, s[i], parent);
    wl_surface_attach(s[i], buffer(fd, 64, 64), 0, 0);
    wl_surface_commit(s[i]);
  }
  wl_subcompositor_destroy(subcompositor);
  wl_surface_attach(parent, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(parent);
  for (int i = 0; i < 400; i++) {
    const int a = i * 7 % 8, b = i * 5 % 8;
    struct wl_surface *other = a == b ? parent : s[b];
    if (i & 1)
      wl_subsurface_place_above(sub[a], other);
    else
      wl_subsurface_place_below(sub[a], other);
    wl_subsurface_set_position(sub[a], i & 2 ? 2147483647 : -2147483647, i);
    if (i & 4)
      wl_subsurface_set_desync(sub[b]);
    else
      wl_subsurface_set_sync(sub[b]);
    wl_surface_commit(s[a]);
    wl_surface_commit(parent);
    if (i % 50 == 0 && wl_display_roundtrip(display) < 0) {
      fail("restacking subsurfaces ended the client");
      return;
    }
  }
  wl_surface_destroy(s[0]);
  wl_subsurface_set_desync(sub[0]);
  wl_subsurface_place_above(sub[0], parent);
  wl_subsurface_destroy(sub[1]);
  wl_surface_destroy(parent);
  for (int i = 0; i < 8; i++) {
    if (i == 1)
      continue;
    wl_subsurface_place_below(sub[i], s[2]);
    wl_subsurface_set_desync(sub[i]);
  }
  if (wl_display_roundtrip(display) < 0) {
    fail("subsurfaces without their parent ended the client");
    return;
  }
  wl_subsurface_place_above(sub[2], s[1]); /* asked of no parent: nothing */
  wl_surface_commit(s[2]);
  if (wl_display_roundtrip(display) < 0)
    fail("a subsurface without a parent ended the client");
}

/* Callbacks and feedback for pictures that never come, for ones replaced and
 * for surfaces that go. */
static void answers(struct wl_display *display) {
  struct wl_surface *surface, *other = wl_compositor_create_surface(compositor);
  window(display, &surface);
  const int fd = memfd_create("answers", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  struct wl_region *region = wl_compositor_create_region(compositor);
  for (int i = 0; i < 500; i++)
    wl_region_subtract(region, i, -2147483647, 2147483647, 2147483647);
  for (int i = 0; i < 500; i++) {
    wl_surface_frame(surface);
    wl_surface_frame(other);
    wl_surface_offset(surface, -2147483647, 2147483647);
    wp_presentation_feedback(presentation, surface);
    wp_presentation_feedback(presentation, other);
    wl_surface_set_buffer_transform(surface, i % 8);
    wl_surface_set_opaque_region(surface, i & 1 ? region : NULL);
    if (i % 3 == 0) {
      wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
      wl_surface_commit(surface);
    }
    if (i % 100 == 0 && wl_display_roundtrip(display) < 0) {
      fail("callbacks and feedback ended the client");
      return;
    }
  }
  wp_presentation_destroy(presentation);
  wl_surface_destroy(other);
  wl_surface_destroy(surface);
  if (wl_display_roundtrip(display) < 0)
    fail("feedback for a surface that is gone ended the client");
}

/* A pool that grows and is gone before its buffers are shown. */
static void grown(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("grown", 0);
  if (fd < 0 || ftruncate(fd, 4096) < 0)
    return;
  struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, 4096);
  wl_surface_attach(
      surface,
      wl_shm_pool_create_buffer(pool, 0, 32, 32, 128, WL_SHM_FORMAT_XRGB8888),
      0, 0);
  wl_surface_commit(surface);
  wl_shm_pool_resize(pool, 1 << 24); /* larger than the file */
  wl_surface_attach(surface,
                    wl_shm_pool_create_buffer(pool, 1 << 20, 1024, 1024, 4096,
                                              WL_SHM_FORMAT_XRGB8888),
                    0, 0);
  wl_surface_damage(surface, 0, 0, 1024, 1024);
  wl_surface_commit(surface);
  wl_shm_pool_destroy(pool);
  for (int i = 0; i < 5 && wl_display_roundtrip(display) >= 0; i++)
    usleep(10000);
}

/* The managers go first, and what they made is used after them. */
static void managers(struct wl_display *display) {
  struct wl_surface *surface;
  struct wp_viewport *view = viewed(display, &surface);
  struct wl_touch *touch = wl_seat_get_touch(seat);
  struct wl_keyboard *keys = wl_seat_get_keyboard(seat);
  struct zwp_linux_dmabuf_feedback_v1 *all =
      zwp_linux_dmabuf_v1_get_default_feedback(dmabuf);
  struct zwp_linux_dmabuf_feedback_v1 *its =
      zwp_linux_dmabuf_v1_get_surface_feedback(dmabuf, surface);
  struct zwp_linux_buffer_params_v1 *params =
      zwp_linux_dmabuf_v1_create_params(dmabuf);
  struct zwp_confined_pointer_v1 *confined =
      zwp_pointer_constraints_v1_confine_pointer(
          constraints, surface, wl_seat_get_pointer(seat), NULL,
          ZWP_POINTER_CONSTRAINTS_V1_LIFETIME_PERSISTENT);
  zwp_linux_dmabuf_v1_destroy(dmabuf);
  wp_viewporter_destroy(viewporter);
  wp_fractional_scale_manager_v1_destroy(fractional);
  zwp_pointer_constraints_v1_destroy(constraints);
  wl_seat_release(seat);
  wl_shm_release(shm);
  wp_viewport_set_destination(view, 10, 10);
  wl_surface_commit(surface);
  wl_surface_destroy(surface);
  if (wl_display_roundtrip(display) < 0) {
    fail("objects without their manager ended the client");
    return;
  }
  zwp_linux_dmabuf_feedback_v1_destroy(its);
  zwp_linux_dmabuf_feedback_v1_destroy(all);
  zwp_linux_buffer_params_v1_destroy(params);
  zwp_confined_pointer_v1_destroy(confined);
  wl_touch_release(touch);
  wl_keyboard_release(keys);
  if (wl_display_roundtrip(display) < 0)
    fail("destroying objects without their manager ended the client");
}

static void base_first(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  xdg_wm_base_destroy(base); /* an error, or nothing: the server lives */
  wl_surface_commit(surface);
  wl_display_roundtrip(display);
}

/* Another client, whose globals replace this one's. */
static struct wl_display *another(void) {
  struct wl_display *display = wl_display_connect(socket_path);
  if (display) {
    wl_registry_add_listener(wl_display_get_registry(display), &listener, NULL);
    wl_display_roundtrip(display);
  }
  return display;
}

/* A paste whose source client leaves before it answers, and one whose reader
 * leaves before the source answers. */
static void vanishing(struct wl_display *display) {
  (void)display;
  struct wl_display *copier = another();
  if (!copier)
    return;
  wl_data_device_set_selection(focused(copier), data_source("text/plain"), 0);
  wl_display_roundtrip(copier);
  struct wl_display *paster = another();
  if (!paster)
    return;
  struct wl_data_device *device = focused(paster);
  int fds[2];
  if (!selected || pipe(fds) < 0) {
    fail("the client with the keyboard was not offered the selection");
    return;
  }
  wl_data_offer_receive(selected, "text/plain", fds[1]);
  close(fds[1]);
  wl_display_roundtrip(paster);
  wl_display_disconnect(copier); /* with the pipe unread in its socket */
  for (int i = 0; i < 100 && selected; i++) {
    wl_display_roundtrip(paster);
    usleep(10000);
  }
  char got[8];
  if (selected || read(fds[0], got, sizeof(got)) != 0)
    fail("the selection or its pipe stayed after the source's client left");
  close(fds[0]);

  wl_data_device_set_selection(device, data_source("text/plain"), 0);
  wl_display_roundtrip(paster);
  struct wl_display *reader = another();
  if (!reader)
    return;
  focused(reader);
  if (!selected || pipe(fds) < 0) {
    fail("the reader was not offered the selection");
    return;
  }
  wl_data_offer_receive(selected, "text/plain", fds[1]);
  close(fds[1]);
  close(fds[0]);
  /* A client that hangs up is ended before what it sent last is read. */
  wl_display_roundtrip(reader);
  wl_display_disconnect(reader);
  if (wl_display_roundtrip(paster) < 0 || sends != 1)
    fail("a paste whose reader left did not reach the source once");
  wl_display_disconnect(paster);
}

static int keymaps[2], keymap_count;
static void keymap(void *data, struct wl_keyboard *keyboard, uint32_t format,
                   int fd, uint32_t size) {
  (void)data, (void)keyboard, (void)format, (void)size;
  if (keymap_count < 2)
    keymaps[keymap_count++] = fd;
}
static void repeat(void *data, struct wl_keyboard *keyboard, int32_t rate,
                   int32_t delay) {
  (void)data, (void)keyboard, (void)rate, (void)delay;
}
/* With no window it never gets the keyboard, and hears no more than these. */
static const struct wl_keyboard_listener keymap_listener = {
    .keymap = keymap, .repeat_info = repeat};

/* All clients share the keymap's file, so none may write into it. A file for
 * each filled the memory when a client asked for thousands and read none. */
static void typed_over(struct wl_display *display) {
  for (int i = 0; i < 2; i++)
    wl_keyboard_add_listener(wl_seat_get_keyboard(seat), &keymap_listener,
                             NULL);
  struct stat a, b;
  if (wl_display_roundtrip(display) < 0 || keymap_count != 2 ||
      fstat(keymaps[0], &a) < 0 || fstat(keymaps[1], &b) < 0) {
    fail("two wl_keyboards, and not two keymaps");
    return;
  }
  char path[32];
  snprintf(path, sizeof(path), "/proc/self/fd/%d", keymaps[0]);
  const int again = open(path, O_RDWR | O_CLOEXEC);
  if (a.st_ino != b.st_ino)
    fail("a keymap in a file of its own for each wl_keyboard");
  else if (pwrite(keymaps[0], "x", 1, 0) >= 0 ||
           pwrite(again, "x", 1, 0) >= 0 || ftruncate(keymaps[0], 0) == 0 ||
           mmap(NULL, 4096, PROT_WRITE, MAP_SHARED, keymaps[0], 0) !=
               MAP_FAILED)
    fail("a client can write into the keymap of all others");
  if (mmap(NULL, 4096, PROT_READ, MAP_SHARED, keymaps[0], 0) == MAP_FAILED)
    fail("a client of before wl_seat 7 cannot map its keymap");
}

static int dismissals;
static void placed(void *data, struct xdg_popup *popup, int x, int y, int width,
                   int height) {
  (void)data;
  (void)popup;
  (void)x;
  (void)y;
  (void)width;
  (void)height;
}
static void dismissed(void *data, struct xdg_popup *popup) {
  (void)data;
  (void)popup;
  dismissals++;
}
static const struct xdg_popup_listener popup_listener = {
    .configure = placed, .popup_done = dismissed};

/* A menu that is open while another client's window comes on top: it would be
 * over that window too. */
static void covered(struct wl_display *display) {
  struct wl_surface *surface, *shown = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = window(display, &surface);
  const int fd = memfd_create("covered", 0);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(surface);
  struct xdg_positioner *p = xdg_wm_base_create_positioner(base);
  xdg_positioner_set_size(p, 64, 64);
  xdg_positioner_set_anchor_rect(p, 0, 0, 1, 1);
  struct xdg_surface *menu = xdg_wm_base_get_xdg_surface(base, shown);
  xdg_surface_add_listener(menu, &surface_listener, NULL);
  xdg_popup_add_listener(xdg_surface_get_popup(menu, xdg, p), &popup_listener,
                         NULL);
  wl_surface_commit(shown);
  wl_display_roundtrip(display);
  wl_surface_attach(shown, buffer(fd, 64, 64), 0, 0);
  wl_surface_commit(shown);
  wl_display_roundtrip(display);
  const int before = dismissals;
  struct wl_display *other = another();
  if (!other)
    return;
  focused(other);
  if (wl_display_roundtrip(display) < 0 || before || dismissals != 1)
    fail("a menu stayed open over another client's window");
  wl_display_disconnect(other);
}

static int entered, unframed, sources, most_sources;
static void mouse_in(void *data, struct wl_pointer *pointer, uint32_t serial,
                     struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
  (void)data, (void)pointer, (void)serial, (void)surface, (void)x, (void)y;
  entered = 1;
}
static void mouse_out(void *data, struct wl_pointer *pointer, uint32_t serial,
                      struct wl_surface *surface) {
  (void)data, (void)pointer, (void)serial, (void)surface;
  entered = 0;
  unframed = 1;
}
static void mouse_moved(void *data, struct wl_pointer *pointer, uint32_t time,
                        wl_fixed_t x, wl_fixed_t y) {
  (void)data, (void)pointer, (void)time, (void)x, (void)y;
}
static void mouse_button(void *data, struct wl_pointer *pointer,
                         uint32_t serial, uint32_t time, uint32_t button,
                         uint32_t state) {
  (void)data, (void)pointer, (void)serial, (void)time, (void)button,
      (void)state;
}
static void mouse_axis(void *data, struct wl_pointer *pointer, uint32_t time,
                       uint32_t axis, wl_fixed_t value) {
  (void)data, (void)pointer, (void)time, (void)axis, (void)value;
}
static void mouse_frame(void *data, struct wl_pointer *pointer) {
  (void)data, (void)pointer;
  most_sources = sources > most_sources ? sources : most_sources;
  sources = unframed = 0;
}
static void mouse_source(void *data, struct wl_pointer *pointer,
                         uint32_t source) {
  (void)data, (void)pointer, (void)source;
  sources++;
}
static void mouse_stop(void *data, struct wl_pointer *pointer, uint32_t time,
                       uint32_t axis) {
  (void)data, (void)pointer, (void)time, (void)axis;
}
static void mouse_steps(void *data, struct wl_pointer *pointer, uint32_t axis,
                        int32_t value120) {
  (void)data, (void)pointer, (void)axis;
  if (abs(value120) != 3 * 120)
    fail("three steps of a wheel are 360");
}
/* No axis_discrete: from version 8 on it must not come, and libwayland ends a
 * client that has no function for what it is sent. */
static const struct wl_pointer_listener mouse_listener = {
    .enter = mouse_in,
    .leave = mouse_out,
    .motion = mouse_moved,
    .button = mouse_button,
    .axis = mouse_axis,
    .frame = mouse_frame,
    .axis_source = mouse_source,
    .axis_stop = mouse_stop,
    .axis_value120 = mouse_steps};

/* No attack: what a client hears when the mouse goes to another's window.
 * Somebody has to move it, and turn and tilt its wheel at once. */
static void left_behind(struct wl_display *display) {
  struct wl_surface *surface;
  window(display, &surface);
  const int fd = memfd_create("left", 0);
  if (fd < 0 || ftruncate(fd, 1080 * 2340 * 4) < 0)
    return;
  wl_surface_attach(surface, buffer(fd, 1080, 2340), 0, 0);
  wl_surface_commit(surface);
  wl_pointer_add_listener(wl_seat_get_pointer(seat), &mouse_listener, NULL);
  for (int i = 0; i < 50 && !entered; i++) {
    usleep(10000);
    wl_display_roundtrip(display);
  }
  struct wl_display *next = entered ? another() : NULL;
  if (!next)
    return; /* nobody moves it in this run */
  window(next, &surface);
  wl_surface_attach(surface, buffer(fd, 1080, 2340), 0, 0);
  wl_surface_commit(surface);
  for (int i = 0; i < 50 && entered; i++) {
    wl_display_roundtrip(next);
    usleep(10000);
    wl_display_roundtrip(display);
  }
  if (entered || unframed)
    fail("the mouse went to another client, and no frame ended its leave");
  if (most_sources != 1)
    fail("a wheel turned and tilted at once: one axis_source in a frame");
  wl_display_disconnect(next);
}

int main(int argc, char **argv) {
  static void (*const attacks[])(struct wl_display *) = {
      far,
      narrow,
      roles,
      joined,
      joined_popups,
      shrink,
      numbers,
      nested,
      popups,
      cursors,
      posing,
      asking,
      tall,
      wide,
      shifted,
      huge,
      negative,
      planes,
      formats,
      nothing_added,
      pulled,
      minus_source,
      empty_source,
      half_unset,
      half_pixels,
      far_source,
      empty_dest,
      minus_dest,
      huge_scale,
      cached_out,
      two_views,
      orphan,
      stretched,
      odd_pixels,
      constrained,
      gestured,
      mimes,
      reused,
      stale,
      dragged,
      drag_selection,
      actions,
      actions_twice,
      finished,
      offer_actions,
      odd_order,
      vanishing,
      deep,
      twice,
      far_layers,
      cut_pixel,
      pulled_layer,
      two_scales,
      shrink_gone,
      cached_back,
      crowd,
      many,
      see_through,
      shredded,
      reads_late,
      typed_over,
      attached_again,
      shown_again,
      unsynced_below,
      covered,
      left_behind,
      uneven_offset,
      uneven_stride,
      window_asks,
      repositioned,
      restacked,
      answers,
      grown,
      managers,
      base_first,
  };
  if (argc != 2)
    return 2;
  socket_path = argv[1];
  for (size_t i = 0; i < sizeof(attacks) / sizeof(attacks[0]); i++) {
    struct wl_display *display = wl_display_connect(argv[1]);
    if (!display) {
      fprintf(stderr, "attack %zu killed the server\n", i);
      return 1;
    }
    compositor = NULL;
    manager = NULL;
    wl_registry_add_listener(wl_display_get_registry(display), &listener, NULL);
    if (wl_display_roundtrip(display) < 0 || !compositor || !subcompositor ||
        !shm || !base || !dmabuf || !viewporter || !fractional || !pixels ||
        !constraints || !manager || !gestures || !presentation || !output)
      return 1;
    attacks[i](display);
    wl_display_disconnect(display);
  }
  struct wl_display *display = wl_display_connect(argv[1]);
  if (!display || wl_display_roundtrip(display) < 0) {
    fprintf(stderr, "the last attack killed the server\n");
    return 1;
  }
  wl_display_disconnect(display);
  return failed;
}
