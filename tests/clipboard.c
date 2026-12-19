/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Copy in one client, paste in another, as foot and a desktop do. Each gets the
 * keyboard by showing the top window. usage: clipboard SOCKET */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

#define UTF8 "text/plain;charset=utf-8"

struct client {
  struct wl_display *display;
  struct wl_compositor *compositor;
  struct wl_shm *shm;
  struct wl_seat *seat;
  struct xdg_wm_base *base;
  struct wl_data_device_manager *manager;
  struct wl_data_device *device;
  int selections; /* heard */
  struct wl_data_offer *offer, *selection;
  char mimes[256]; /* of the newest offer, each after a space */
};

static int failed;
static void expect(bool ok, const char *what) {
  if (!ok) {
    fprintf(stderr, "FAILED: %s\n", what);
    failed = 1;
  }
}

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
  (void)version;
  struct client *c = data;
  if (!strcmp(interface, wl_compositor_interface.name))
    c->compositor =
        wl_registry_bind(registry, name, &wl_compositor_interface, 4);
  else if (!strcmp(interface, wl_shm_interface.name))
    c->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
  else if (!strcmp(interface, wl_seat_interface.name))
    c->seat = wl_registry_bind(registry, name, &wl_seat_interface, 1);
  else if (!strcmp(interface, xdg_wm_base_interface.name))
    c->base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
  else if (!strcmp(interface, wl_data_device_manager_interface.name))
    c->manager =
        wl_registry_bind(registry, name, &wl_data_device_manager_interface, 3);
}
static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}
static const struct wl_registry_listener registry_listener = {global,
                                                              global_remove};

static void mime(void *data, struct wl_data_offer *offer, const char *type) {
  (void)offer;
  struct client *c = data;
  const size_t used = strlen(c->mimes);
  snprintf(c->mimes + used, sizeof(c->mimes) - used, " %s", type);
}
static const struct wl_data_offer_listener offer_listener = {.offer = mime};

static void data_offer(void *data, struct wl_data_device *device,
                       struct wl_data_offer *offer) {
  (void)device;
  struct client *c = data;
  c->offer = offer;
  c->mimes[0] = 0;
  wl_data_offer_add_listener(offer, &offer_listener, c);
}
static void selection(void *data, struct wl_data_device *device,
                      struct wl_data_offer *offer) {
  (void)device;
  struct client *c = data;
  if (c->selection)
    wl_data_offer_destroy(c->selection);
  c->selection = offer;
  c->selections++;
}
static const struct wl_data_device_listener device_listener = {
    .data_offer = data_offer, .selection = selection};

static void configure(void *data, struct xdg_surface *surface,
                      uint32_t serial) {
  (void)data;
  xdg_surface_ack_configure(surface, serial);
}
static const struct xdg_surface_listener surface_listener = {configure};

static void roundtrip(struct client *c) {
  if (wl_display_roundtrip(c->display) < 0) {
    fprintf(stderr, "the server ended a client\n");
    exit(1);
  }
}

static struct client *connect_to(const char *socket) {
  struct client *c = calloc(1, sizeof(*c));
  c->display = wl_display_connect(socket);
  if (!c->display)
    exit(1);
  wl_registry_add_listener(wl_display_get_registry(c->display),
                           &registry_listener, c);
  roundtrip(c);
  if (!c->manager) {
    fprintf(stderr, "no wl_data_device_manager\n");
    exit(1);
  }
  c->device = wl_data_device_manager_get_data_device(c->manager, c->seat);
  wl_data_device_add_listener(c->device, &device_listener, c);
  roundtrip(c);
  return c;
}

/* A window with something in it is the top one, and gets the keyboard. */
static void show_window(struct client *c) {
  struct wl_surface *surface = wl_compositor_create_surface(c->compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(c->base, surface);
  xdg_surface_add_listener(xdg, &surface_listener, NULL);
  xdg_surface_get_toplevel(xdg);
  wl_surface_commit(surface);
  roundtrip(c);
  const int fd = memfd_create("clipboard", MFD_CLOEXEC);
  if (fd < 0 || ftruncate(fd, 64 * 64 * 4) < 0)
    exit(1);
  struct wl_shm_pool *pool = wl_shm_create_pool(c->shm, fd, 64 * 64 * 4);
  wl_surface_attach(surface,
                    wl_shm_pool_create_buffer(pool, 0, 64, 64, 64 * 4,
                                              WL_SHM_FORMAT_XRGB8888),
                    0, 0);
  wl_surface_commit(surface);
  close(fd);
  roundtrip(c);
}

static int sends, cancels;
static void target(void *data, struct wl_data_source *source,
                   const char *type) {
  (void)data;
  (void)source;
  (void)type;
}
static void send_data(void *data, struct wl_data_source *source,
                      const char *type, int fd) {
  (void)source;
  sends++;
  expect(!strcmp(type, UTF8), "the paste asked for the type it was offered");
  if (write(fd, data, strlen(data)) < 0)
    perror("write");
  close(fd);
}
static void cancelled(void *data, struct wl_data_source *source) {
  (void)data;
  (void)source;
  cancels++;
}
static const struct wl_data_source_listener source_listener = {
    .target = target, .send = send_data, .cancelled = cancelled};

static struct wl_data_source *copy(struct client *c, const char *type,
                                   const char *text) {
  struct wl_data_source *source =
      wl_data_device_manager_create_data_source(c->manager);
  wl_data_source_add_listener(source, &source_listener, (void *)text);
  wl_data_source_offer(source, type);
  wl_data_device_set_selection(c->device, source, 0);
  roundtrip(c);
  return source;
}

int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  struct client *a = connect_to(argv[1]);
  show_window(a);
  struct wl_data_source *first = copy(a, "text/plain", "first");
  copy(a, UTF8, "hello");
  expect(cancels == 1, "the selection that was replaced heard cancelled");

  struct client *b = connect_to(argv[1]);
  expect(b->selections == 0, "a client without the keyboard heard nothing");
  show_window(b);
  expect(b->selections == 1 && b->selection == b->offer,
         "the client that got the keyboard heard the selection");
  expect(!strcmp(b->mimes, " " UTF8), "with the one type of the newest copy");

  int fds[2];
  if (!b->selection || pipe(fds) < 0)
    return 1;
  wl_data_offer_receive(b->selection, UTF8, fds[1]);
  close(fds[1]);
  roundtrip(b);
  roundtrip(a); /* the source writes, then closes */
  char got[16] = {0};
  size_t used = 0;
  ssize_t n;
  while (used < sizeof(got) - 1 &&
         (n = read(fds[0], got + used, sizeof(got) - 1 - used)) > 0)
    used += (size_t)n;
  close(fds[0]);
  expect(!strcmp(got, "hello"), "the paste read hello, and then the end");
  expect(sends == 1, "the source was asked once");

  wl_data_source_destroy(first); /* not the selection: changes nothing */
  roundtrip(a);
  roundtrip(b);
  expect(b->selections == 1, "a source that was replaced is gone quietly");

  copy(a, UTF8, "again");
  roundtrip(b);
  expect(b->selections == 2 && b->selection, "a new copy reaches the paste");
  wl_data_device_set_selection(a->device, NULL, 0);
  roundtrip(a);
  roundtrip(b);
  expect(b->selections == 3 && !b->selection,
         "a selection cleared by a client without the keyboard is cleared for "
         "the one with it");
  expect(cancels == 3, "and its source heard cancelled");

  wl_data_source_destroy(copy(a, UTF8, "last"));
  roundtrip(a);
  roundtrip(b);
  expect(b->selections == 5 && !b->selection,
         "the selection goes with its source");

  wl_display_disconnect(b->display);
  wl_display_disconnect(a->display);
  if (!failed)
    printf("copied and pasted\n");
  return failed;
}
