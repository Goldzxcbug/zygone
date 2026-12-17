/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

#include <errno.h>
#include <linux/input.h>
#include <stdlib.h>
#include <unistd.h>

struct finger {
  int id;   /* from the kernel, -1 when lifted */
  int x, y; /* in the touchscreen's own units */
  bool changed;

  struct surface
      *surface; /* where it went down, NULL if nowhere or gone since */
  struct wl_listener surface_destroyed;
  int surface_x, surface_y;
  bool down;
};

struct touch_device {
  struct server *server;
  struct wl_event_source *source;
  int max_x, max_y, slot;
  bool dropped; /* the kernel lost events, ignore the rest of this packet */
  struct finger fingers[MAX_FINGERS];
};

/* Every wl_touch of the client that owns the finger's surface. */
#define FOR_EACH_TOUCH(t, finger, server)                                      \
  wl_resource_for_each(                                                        \
      t, &(server)->touches) if ((finger)->surface &&                          \
                                 wl_resource_get_client(t) ==                  \
                                     wl_resource_get_client(                   \
                                         (finger)->surface->resource))

static void finger_forget(struct finger *finger) {
  if (finger->surface)
    wl_list_remove(&finger->surface_destroyed.link);
  finger->surface = NULL;
}

static void finger_surface_gone(struct wl_listener *listener, void *data) {
  (void)data;
  struct finger *finger = wl_container_of(listener, finger, surface_destroyed);
  finger_forget(finger);
}

static void finger_down(struct server *server, struct finger *finger, int index,
                        double x, double y) {
  int count;
  const struct placed *placed = scene(server, &count);
  while (count > 0 &&
         !surface_takes_input(placed[count - 1].surface,
                              x - placed[count - 1].x, y - placed[count - 1].y))
    count--;
  finger->down = true;
  struct surface *surface = count > 0 ? placed[count - 1].surface : NULL;
  popups_dismiss(server,
                 surface ? wl_resource_get_client(surface->resource) : NULL);
  if (!surface)
    return;
  finger->surface = surface;
  finger->surface_x = placed[count - 1].x;
  finger->surface_y = placed[count - 1].y;
  finger->surface_destroyed.notify = finger_surface_gone;
  wl_signal_add(&surface->destroyed, &finger->surface_destroyed);
  const uint32_t serial = wl_display_next_serial(server->display);
  struct wl_resource *touch;
  FOR_EACH_TOUCH(touch, finger, server)
  wl_touch_send_down(touch, serial, (uint32_t)now_ms(), surface->resource,
                     index, wl_fixed_from_double(x - finger->surface_x),
                     wl_fixed_from_double(y - finger->surface_y));
}

static void finger_up(struct server *server, struct finger *finger, int index) {
  const uint32_t serial = wl_display_next_serial(server->display);
  struct wl_resource *touch;
  FOR_EACH_TOUCH(touch, finger, server)
  wl_touch_send_up(touch, serial, (uint32_t)now_ms(), index);
  finger->down = false;
}

static void end_packet(struct touch_device *device) {
  struct server *server = device->server;
  struct wl_resource *touch;
  struct wl_client *clients[MAX_FINGERS] = {0};
  for (int i = 0; i < MAX_FINGERS; i++) {
    struct finger *finger = &device->fingers[i];
    if (!finger->changed)
      continue;
    finger->changed = false;
    const double x =
        (double)finger->x * server->panel->width / (device->max_x + 1);
    const double y =
        (double)finger->y * server->panel->height / (device->max_y + 1);
    if (finger->id >= 0 && !finger->down) {
      finger_down(server, finger, i, x, y);
    } else if (finger->id < 0 && finger->down) {
      finger_up(server, finger, i);
    } else {
      FOR_EACH_TOUCH(touch, finger, server)
      wl_touch_send_motion(touch, (uint32_t)now_ms(), i,
                           wl_fixed_from_double(x - finger->surface_x),
                           wl_fixed_from_double(y - finger->surface_y));
    }
    if (finger->surface)
      clients[i] = wl_resource_get_client(finger->surface->resource);
    if (!finger->down)
      finger_forget(finger);
  }
  wl_resource_for_each(touch, &server->touches) {
    for (int i = 0; i < MAX_FINGERS; i++) {
      if (clients[i] == wl_resource_get_client(touch)) {
        wl_touch_send_frame(touch);
        break;
      }
    }
  }
}

static void lift_all(struct touch_device *device) {
  for (int i = 0; i < MAX_FINGERS; i++) {
    device->fingers[i].changed = device->fingers[i].down;
    device->fingers[i].id = -1;
  }
  end_packet(device);
}

static void handle(struct touch_device *device,
                   const struct input_event *event) {
  if (event->type == EV_SYN && event->code == SYN_DROPPED) {
    device->dropped = true;
    lift_all(device);
    return;
  }
  if (event->type == EV_SYN && event->code == SYN_REPORT) {
    if (!device->dropped)
      end_packet(device);
    device->dropped = false;
    return;
  }
  if (event->type != EV_ABS || device->dropped)
    return;
  if (event->code == ABS_MT_SLOT) {
    device->slot = event->value;
    return;
  }
  if (device->slot < 0 || device->slot >= MAX_FINGERS)
    return;
  struct finger *finger = &device->fingers[device->slot];
  switch (event->code) {
  case ABS_MT_TRACKING_ID:
    /* A new finger in a slot whose old one was never lifted in a packet of its
     * own. */
    if (event->value >= 0 && finger->down && finger->id != event->value) {
      finger_up(device->server, finger, device->slot);
      finger_forget(finger);
    }
    finger->id = event->value;
    break;
  case ABS_MT_POSITION_X:
    finger->x = event->value;
    break;
  case ABS_MT_POSITION_Y:
    finger->y = event->value;
    break;
  default:
    return;
  }
  finger->changed = true;
}

static int touch_ready(int fd, uint32_t mask, void *data) {
  (void)mask;
  struct touch_device *device = data;
  struct input_event events[64];
  const ssize_t size = read(fd, events, sizeof(events));
  if (size <= 0) {
    if (size < 0 && (errno == EAGAIN || errno == EINTR))
      return 0;
    lift_all(device); /* the touchscreen was taken away */
    wl_event_source_remove(device->source);
    device->source = NULL;
    return 0;
  }
  for (size_t i = 0; i < (size_t)size / sizeof(events[0]); i++)
    handle(device, &events[i]);
  return 0;
}

bool server_add_touch(struct server *server, int fd, int max_x, int max_y) {
  struct touch_device *device =
      server->touch_device ? NULL : calloc(1, sizeof(*device));
  if (!device || max_x < 1 || max_y < 1) {
    free(device);
    return false;
  }
  *device =
      (struct touch_device){.server = server, .max_x = max_x, .max_y = max_y};
  for (int i = 0; i < MAX_FINGERS; i++)
    device->fingers[i].id = -1;
  device->source = wl_event_loop_add_fd(server->loop, fd, WL_EVENT_READABLE,
                                        touch_ready, device);
  if (!device->source) {
    free(device);
    return false;
  }
  server->touch_device = device;
  return true;
}

void seat_finish(struct server *server) {
  if (server->touch_device && server->touch_device->source)
    wl_event_source_remove(server->touch_device->source);
  free(server->touch_device);
}

/* wl_seat */

static void release(struct wl_client *client, struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static const struct wl_touch_interface touch_impl = {.release = release};

static void touch_gone(struct wl_resource *resource) {
  wl_list_remove(wl_resource_get_link(resource));
}

static void get_touch(struct wl_client *client, struct wl_resource *resource,
                      uint32_t id) {
  struct server *server = wl_resource_get_user_data(resource);
  struct wl_resource *touch = wl_resource_create(
      client, &wl_touch_interface, wl_resource_get_version(resource), id);
  if (!touch) {
    wl_resource_post_no_memory(resource);
    return;
  }
  wl_resource_set_implementation(touch, &touch_impl, server, touch_gone);
  wl_list_insert(&server->touches, wl_resource_get_link(touch));
}

static void no_pointer(struct wl_client *client, struct wl_resource *resource,
                       uint32_t id) {
  (void)client;
  (void)id;
  wl_resource_post_error(resource, WL_SEAT_ERROR_MISSING_CAPABILITY,
                         "there is only a touchscreen");
}

static const struct wl_seat_interface seat_impl = {.get_pointer = no_pointer,
                                                   .get_keyboard = no_pointer,
                                                   .get_touch = get_touch,
                                                   .release = release};

static void seat_bind(struct wl_client *client, void *data, uint32_t version,
                      uint32_t id) {
  struct wl_resource *resource =
      wl_resource_create(client, &wl_seat_interface, (int)version, id);
  if (!resource) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &seat_impl, data, NULL);
  wl_seat_send_capabilities(resource, WL_SEAT_CAPABILITY_TOUCH);
  if (version >= WL_SEAT_NAME_SINCE_VERSION)
    wl_seat_send_name(resource, "seat0");
}

void seat_init(struct server *server) {
  wl_global_create(server->display, &wl_seat_interface, 7, server, seat_bind);
}
