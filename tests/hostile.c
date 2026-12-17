/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Clients that try to crash the server. A guest is not trusted, so the worst
 * that may happen to the server is that it ends that client. usage: hostile
 * SOCKET */
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

static struct wl_compositor *compositor;
static struct wl_subcompositor *subcompositor;
static struct wl_shm *shm;
static struct wl_seat *seat;
static struct xdg_wm_base *base;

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
    seat = wl_registry_bind(registry, name, &wl_seat_interface, 7);
  else if (!strcmp(interface, xdg_wm_base_interface.name))
    base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 3);
}

static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}

static const struct wl_registry_listener listener = {global, global_remove};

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
  fprintf(stderr, "100000 nested surfaces were accepted\n");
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
    fprintf(stderr, "a window was accepted as a cursor\n");
}

int main(int argc, char **argv) {
  static void (*const attacks[])(struct wl_display *) = {
      shrink, numbers, nested, popups, cursors};
  if (argc != 2)
    return 2;
  for (size_t i = 0; i < sizeof(attacks) / sizeof(attacks[0]); i++) {
    struct wl_display *display = wl_display_connect(argv[1]);
    if (!display) {
      fprintf(stderr, "attack %zu killed the server\n", i);
      return 1;
    }
    compositor = NULL;
    wl_registry_add_listener(wl_display_get_registry(display), &listener, NULL);
    if (wl_display_roundtrip(display) < 0 || !compositor || !subcompositor ||
        !shm || !base)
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
  return 0;
}
