/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* A window that draws at twice its size, like a scaled KWin. It has to fill the
 * panel pixel for pixel, and to be touched in its own units. usage: scaled
 * SOCKET IMAGE TOUCH_FIFO DEVICE_FIFO WIDTH HEIGHT */
#include <fcntl.h>
#include <linux/input.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

#define PAD 16 /* of the fake panel's rows */
#define SCALE 2

static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *base;
static int told_width, told_height;
static double touch_x, touch_y, mouse_x, mouse_y;

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
  (void)data;
  (void)version;
  if (!strcmp(interface, wl_compositor_interface.name))
    compositor = wl_registry_bind(registry, name, &wl_compositor_interface, 4);
  else if (!strcmp(interface, wl_subcompositor_interface.name))
    subcompositor =
        wl_registry_bind(registry, name, &wl_subcompositor_interface, 1);
  else if (!strcmp(interface, wl_shm_interface.name))
    shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
  else if (!strcmp(interface, wl_seat_interface.name))
    seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
  else if (!strcmp(interface, xdg_wm_base_interface.name))
    base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
}
static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}
static const struct wl_registry_listener registry_listener = {global,
                                                              global_remove};

static void configure(void *data, struct xdg_surface *surface,
                      uint32_t serial) {
  (void)data;
  xdg_surface_ack_configure(surface, serial);
}
static const struct xdg_surface_listener surface_listener = {configure};

static void size(void *data, struct xdg_toplevel *toplevel, int width,
                 int height, struct wl_array *states) {
  (void)data;
  (void)toplevel;
  (void)states;
  told_width = width;
  told_height = height;
}
static void closed(void *data, struct xdg_toplevel *toplevel) {
  (void)data;
  (void)toplevel;
}
static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = size, .close = closed};

static void down(void *data, struct wl_touch *touch, uint32_t serial,
                 uint32_t time, struct wl_surface *surface, int id,
                 wl_fixed_t x, wl_fixed_t y) {
  (void)data;
  (void)touch;
  (void)serial;
  (void)time;
  (void)surface;
  (void)id;
  touch_x = wl_fixed_to_double(x);
  touch_y = wl_fixed_to_double(y);
}
static void up(void *data, struct wl_touch *touch, uint32_t serial,
               uint32_t time, int id) {
  (void)data;
  (void)touch;
  (void)serial;
  (void)time;
  (void)id;
}
static void moved(void *data, struct wl_touch *touch, uint32_t time, int id,
                  wl_fixed_t x, wl_fixed_t y) {
  down(data, touch, 0, time, NULL, id, x, y);
}
static void nothing(void *data, struct wl_touch *touch) {
  (void)data;
  (void)touch;
}
static const struct wl_touch_listener touch_listener = {.down = down,
                                                        .up = up,
                                                        .motion = moved,
                                                        .frame = nothing,
                                                        .cancel = nothing};

static void motion(void *data, struct wl_pointer *pointer, uint32_t time,
                   wl_fixed_t x, wl_fixed_t y) {
  (void)data;
  (void)pointer;
  (void)time;
  mouse_x = wl_fixed_to_double(x);
  mouse_y = wl_fixed_to_double(y);
}
static void enter(void *data, struct wl_pointer *pointer, uint32_t serial,
                  struct wl_surface *surface, wl_fixed_t x, wl_fixed_t y) {
  (void)serial;
  (void)surface;
  motion(data, pointer, 0, x, y);
}
static void leave(void *data, struct wl_pointer *pointer, uint32_t serial,
                  struct wl_surface *surface) {
  (void)data;
  (void)pointer;
  (void)serial;
  (void)surface;
}
static const struct wl_pointer_listener pointer_listener = {
    .enter = enter, .leave = leave, .motion = motion};

/* No two neighbours look the same, so a pixel that is off by one shows. */
static uint32_t pattern(int x, int y) {
  return 0xff000000u | (uint32_t)(x * 7 + y * 13) % 251 << 16 |
         (uint32_t)(x % 2 * 200) << 8 | (uint32_t)(y % 2 * 200);
}

static struct wl_buffer *buffer(int width, int height, uint32_t colour) {
  const size_t bytes = (size_t)width * (size_t)height * 4;
  const int fd = memfd_create("scaled", MFD_CLOEXEC);
  uint32_t *pixels;
  if (fd < 0 || ftruncate(fd, (off_t)bytes) < 0 ||
      (pixels = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0)) ==
          MAP_FAILED) {
    perror("buffer");
    exit(1);
  }
  for (int y = 0; y < height; y++)
    for (int x = 0; x < width; x++)
      pixels[y * width + x] = colour ? colour : pattern(x, y);
  struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int)bytes);
  return wl_shm_pool_create_buffer(pool, 0, width, height, width * 4,
                                   WL_SHM_FORMAT_XRGB8888);
}

static void settle(struct wl_display *display) {
  for (int i = 0; i < 20; i++) {
    if (wl_display_roundtrip(display) < 0) {
      fprintf(stderr, "the server ended us\n");
      exit(1);
    }
    usleep(10000);
  }
}

static void send_events(const char *path, const struct input_event *events,
                        size_t bytes) {
  const int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0 || write(fd, events, bytes) != (ssize_t)bytes)
    perror(path);
  close(fd);
}

static int failed;
static void expect(const char *what, double got_x, double got_y, double x,
                   double y) {
  if (got_x == x && got_y == y)
    return;
  fprintf(stderr, "%s: got %g,%g, wanted %g,%g\n", what, got_x, got_y, x, y);
  failed = 1;
}

int main(int argc, char **argv) {
  if (argc != 7)
    return 2;
  const int width = atoi(argv[5]), height = atoi(argv[6]);
  struct wl_display *display = wl_display_connect(argv[1]);
  if (!display)
    return 1;
  struct wl_registry *registry = wl_display_get_registry(display);
  wl_registry_add_listener(registry, &registry_listener, NULL);
  wl_display_roundtrip(display);

  struct wl_surface *surface = wl_compositor_create_surface(compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(base, surface);
  xdg_surface_add_listener(xdg, &surface_listener, NULL);
  struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg);
  xdg_toplevel_add_listener(toplevel, &toplevel_listener, NULL);
  wl_surface_commit(surface);
  settle(display);
  expect("size before the scale", told_width, told_height, width, height);

  wl_surface_set_buffer_scale(surface, SCALE);
  wl_surface_attach(surface, buffer(width, height, 0), 0, 0);
  wl_surface_damage(surface, 0, 0, width, height);
  /* One pixel for each unit, so each of them is four on the panel. */
  struct wl_surface *child = wl_compositor_create_surface(compositor);
  struct wl_subsurface *sub =
      wl_subcompositor_get_subsurface(subcompositor, child, surface);
  wl_subsurface_set_position(sub, 100, 100);
  wl_surface_attach(child, buffer(10, 10, 0xff123456), 0, 0);
  wl_surface_commit(child);
  wl_surface_commit(surface);
  wl_touch_add_listener(wl_seat_get_touch(seat), &touch_listener, NULL);
  wl_pointer_add_listener(wl_seat_get_pointer(seat), &pointer_listener, NULL);
  settle(display);
  expect("size at the scale", told_width, told_height, width / SCALE,
         height / SCALE);

  const size_t bytes = (size_t)(width + PAD) * (size_t)height * 4;
  const int image = open(argv[2], O_RDONLY | O_CLOEXEC);
  const uint8_t *panel = mmap(NULL, bytes, PROT_READ, MAP_SHARED, image, 0);
  if (panel == MAP_FAILED) {
    perror(argv[2]);
    return 1;
  }
  int wrong = 0;
  for (int y = 0; y < height; y++)
    for (int x = 0; x < width; x++) {
      const uint8_t *p = panel + ((size_t)y * (size_t)(width + PAD) + x) * 4;
      const uint32_t got = 0xff000000u | p[0] << 16 | p[1] << 8 | p[2];
      const bool in_child = x >= 200 && x < 220 && y >= 200 && y < 220;
      wrong += got != (in_child ? 0xff123456 : pattern(x, y));
    }
  if (wrong) {
    fprintf(stderr, "%d wrong pixels\n", wrong);
    failed = 1;
  }

  const struct input_event finger[] = {
      {.type = EV_ABS, .code = ABS_MT_SLOT, .value = 0},
      {.type = EV_ABS, .code = ABS_MT_TRACKING_ID, .value = 1},
      {.type = EV_ABS, .code = ABS_MT_POSITION_X, .value = 401},
      {.type = EV_ABS, .code = ABS_MT_POSITION_Y, .value = 601},
      {.type = EV_SYN, .code = SYN_REPORT}};
  send_events(argv[3], finger, sizeof(finger));
  settle(display);
  expect("finger", touch_x, touch_y, 200.5, 300.5);

  /* From the middle of the panel, at 1.5 pixels a step. */
  const struct input_event mouse[] = {
      {.type = EV_REL, .code = REL_X, .value = 100},
      {.type = EV_REL, .code = REL_Y, .value = 50},
      {.type = EV_SYN, .code = SYN_REPORT}};
  send_events(argv[4], mouse, sizeof(mouse));
  settle(display);
  expect("mouse", mouse_x, mouse_y, (width / 2 + 150) / 2.0,
         (height / 2 + 75) / 2.0);
  return failed;
}
