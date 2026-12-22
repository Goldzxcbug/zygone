/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "../include/control.h"
#include "internal.h"

#include <errno.h>
#include <linux/input.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

struct finger {
  int id;   /* from the kernel, -1 when lifted */
  int x, y; /* in the touchscreen's own units */
  int pressure;
  bool changed;

  bool touching;

  struct surface
      *surface; /* where it went down, NULL if nowhere or gone since */
  struct wl_listener surface_destroyed;
  int surface_x, surface_y, surface_scale;
  bool down;
  bool menu; /* went down on Zygone's menu or its handle: never the guest's */
  bool keys; /* went down on Zygone's keyboard: the same */
};

struct touch_device {
  struct server *server;
  struct wl_event_source *source;
  int fd, max_x, max_y, slot;
  bool pressure; /* it has the axis: a slot without pressure is no finger */
  bool dropped;  /* the kernel lost events, ignore the rest of this packet */
  struct finger fingers[MAX_FINGERS];
  struct pad *pad;       /* the server's, or a real touchpad's own */
  struct touchpad shape; /* a real touchpad's, no width for the touchscreen */
  struct pad own;
};

/* Every wl_touch of the client that owns the finger's surface. */
#define FOR_EACH_TOUCH(t, finger, server)                                      \
  wl_resource_for_each(                                                        \
      t, &(server)->touches) if ((finger)->surface &&                          \
                                 wl_resource_get_client(t) ==                  \
                                     wl_resource_get_client(                   \
                                         (finger)->surface->resource))

/* From the panel to the units of the surface under the finger. */
static wl_fixed_t to_surface(const struct finger *finger, double panel,
                             int surface) {
  return wl_fixed_from_double((panel - surface) / finger->surface_scale);
}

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
  const struct placed *placed = placed_at(server, x, y);
  finger->down = true;
  struct surface *surface = placed ? placed->surface : NULL;
  pointer_hide(server);
  popups_dismiss(server,
                 surface ? wl_resource_get_client(surface->resource) : NULL);
  if (!surface)
    return;
  finger->surface = surface;
  finger->surface_x = placed->x;
  finger->surface_y = placed->y;
  finger->surface_scale = placed->scale;
  finger->surface_destroyed.notify = finger_surface_gone;
  wl_signal_add(&surface->destroyed, &finger->surface_destroyed);
  const uint32_t serial = wl_display_next_serial(server->display);
  struct wl_resource *touch;
  FOR_EACH_TOUCH(touch, finger, server)
  wl_touch_send_down(touch, serial, (uint32_t)now_ms(), surface->resource,
                     index, to_surface(finger, x, finger->surface_x),
                     to_surface(finger, y, finger->surface_y));
}

static void finger_up(struct server *server, struct finger *finger, int index) {
  const uint32_t serial = wl_display_next_serial(server->display);
  struct wl_resource *touch;
  FOR_EACH_TOUCH(touch, finger, server)
  wl_touch_send_up(touch, serial, (uint32_t)now_ms(), index);
  finger->down = false;
}

/* Android's rule: a slot in use with no pressure is a hovering finger, not a
 * touch. Some touchscreens open every slot on each tap and give pressure only
 * to the fingers there are. */
static bool pressed(const struct touch_device *device,
                    const struct finger *finger) {
  return finger->id >= 0 && (!device->pressure || finger->pressure > 0);
}

static void add_capabilities(struct server *server, uint32_t more) {
  const uint32_t had = server->capabilities;
  server->capabilities |= more;
  struct wl_resource *seat;
  if (server->capabilities != had)
    wl_resource_for_each(seat, &server->seats)
        wl_seat_send_capabilities(seat, server->capabilities);
}

/* A real touchpad's packet: its place on the panel is nowhere, so neither the
 * menu nor a client's touch has a part in it. */
static void end_pad_packet(struct touch_device *device) {
  struct server *server = device->server;
  struct pad *pad = device->pad;
  const struct touchpad *shape = &device->shape;
  const double pixels =
      (double)server->panel->width / server->panel->width_mm; /* in a mm */
  bool used = pad->keys[0] || pad->keys[1] || pad->keys[2];
  pad->width = shape->width_mm * pixels;
  pad->height = shape->height_mm * pixels;
  for (int i = 0; i < MAX_FINGERS; i++) {
    struct finger *finger = &device->fingers[i];
    const bool on = pressed(device, finger);
    used |= on;
    if (finger->changed)
      touchpad_finger(
          pad, i, on,
          ((double)finger->x - shape->x) * pad->width / shape->width,
          ((double)finger->y - shape->y) * pad->height / shape->height);
    finger->changed = false;
  }
  /* Only now, not when it was found: Samsung's phones have a touchpad that
   * nobody ever uses, and a desktop would take it for a mouse. */
  if (used)
    add_capabilities(server, WL_SEAT_CAPABILITY_POINTER);
  if (used && (!server->pointer.visible || !server->pointer.focus)) {
    pointer_motion(server, 0, 0); /* a scroll may come first */
    pointer_frame(server);
  }
  touchpad_packet(pad);
}

static void end_packet(struct touch_device *device) {
  struct server *server = device->server;
  if (server->events.active)
    server->events.active(server->events.data, true);
  if (device->shape.width) {
    end_pad_packet(device);
    return;
  }
  struct wl_resource *touch;
  struct wl_client *clients[MAX_FINGERS] = {0};
  const bool pad = server->pad.on;
  for (int i = 0; i < MAX_FINGERS; i++) {
    struct finger *finger = &device->fingers[i];
    if (!finger->changed)
      continue;
    finger->changed = false;
    /* Where on the glass, below the camera's lines, and then turned and
     * zoomed as the picture is: the touchscreen does neither. */
    const struct panel *panel = server->panel;
    const int glass_w = panel->glass.width, glass_h = panel->glass.height;
    const double gx = (double)finger->x * glass_w / (device->max_x + 1);
    const double gy =
        (double)finger->y * (glass_h + panel->top) / (device->max_y + 1) -
        panel->top;
    const double zoom = (panel->zoom > 0 ? panel->zoom : 100) / 100.0;
    const double x = (panel->turn == 90    ? gy
                      : panel->turn == 180 ? glass_w - gx
                      : panel->turn == 270 ? glass_h - gy
                                           : gx) /
                     zoom;
    const double y = (panel->turn == 90    ? glass_w - gx
                      : panel->turn == 180 ? glass_h - gy
                      : panel->turn == 270 ? gx
                                           : gy) /
                     zoom;
    if (pressed(device, finger) && !finger->touching && !finger->down)
      finger->menu = menu_wants(server, x, y);
    if (finger->menu) {
      menu_finger(server, pressed(device, finger), x, y);
      /* Still touching while it is down: else its next move would be taken
       * for a new finger, and one that slid off the handle went to the guest
       * in the middle of it. */
      finger->menu = finger->touching = pressed(device, finger);
      continue;
    }
    if (pressed(device, finger) && !finger->touching && !finger->down)
      finger->keys = osk_wants(server, i, x, y);
    if (finger->keys) { /* it stays on its key wherever it moves */
      finger->keys = finger->touching = pressed(device, finger);
      if (!finger->keys)
        osk_lift(server, i);
      continue;
    }
    const bool on = pressed(device, finger);
    finger->touching = on;
    touchpad_finger(&server->pad, i, on, x, y);
    if (pad)
      continue;
    if (on && !finger->down) {
      finger_down(server, finger, i, x, y);
    } else if (!on && finger->down) {
      finger_up(server, finger, i);
    } else {
      FOR_EACH_TOUCH(touch, finger, server)
      wl_touch_send_motion(touch, (uint32_t)now_ms(), i,
                           to_surface(finger, x, finger->surface_x),
                           to_surface(finger, y, finger->surface_y));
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
  touchpad_packet(&server->pad);
}

static void lift_all(struct touch_device *device) {
  for (int i = 0; i < MAX_FINGERS; i++) {
    device->fingers[i].changed = device->fingers[i].down;
    device->fingers[i].touching = false;
    device->fingers[i].menu = false; /* taken away, not a tap */
    if (device->fingers[i].keys)
      osk_lift(device->server, i); /* its key would stay down */
    device->fingers[i].keys = false;
    device->fingers[i].id = -1;
  }
  touchpad_cancel(device->pad);
  end_packet(device);
}

/* The kernel only tells what changes: a slot when it is another one than
 * before, a position when it moved. So whoever missed events has to ask where
 * things are. Fingers that are down now stay unknown until they are lifted. */
static void ask_device(struct touch_device *device) {
  struct {
    uint32_t code;
    int values[MAX_FINGERS];
  } x = {.code = ABS_MT_POSITION_X}, y = {.code = ABS_MT_POSITION_Y},
    pressure = {.code = ABS_MT_PRESSURE};
  struct input_absinfo slot;
  if (ioctl(device->fd, EVIOCGABS(ABS_MT_SLOT), &slot) == 0)
    device->slot = slot.value;
  const bool has_x = ioctl(device->fd, EVIOCGMTSLOTS(sizeof(x)), &x) >= 0,
             has_y = ioctl(device->fd, EVIOCGMTSLOTS(sizeof(y)), &y) >= 0,
             has_pressure = device->pressure &&
                            ioctl(device->fd, EVIOCGMTSLOTS(sizeof(pressure)),
                                  &pressure) >= 0;
  for (int i = 0; i < MAX_FINGERS; i++) {
    struct finger *finger = &device->fingers[i];
    finger->id = -1;
    finger->changed = false;
    if (has_x)
      finger->x = x.values[i];
    if (has_y)
      finger->y = y.values[i];
    if (has_pressure)
      finger->pressure = pressure.values[i];
  }
}

/* send is false while the panel is off. What the touchscreen says then is
 * still followed, or the first touch after it would be put into the wrong
 * slot. */
static void handle(struct touch_device *device, const struct input_event *event,
                   bool send) {
  if (event->type == EV_SYN && event->code == SYN_DROPPED) {
    device->dropped = true;
    lift_all(device);
    return;
  }
  if (event->type == EV_SYN && event->code == SYN_REPORT) {
    if (device->dropped)
      ask_device(device);
    else if (send)
      end_packet(device);
    else /* a finger that rests on the dark panel is no touch when it wakes */
      for (int i = 0; i < MAX_FINGERS; i++)
        device->fingers[i].changed = device->fingers[i].touching = false,
        device->fingers[i].id = -1;
    device->dropped = false;
    return;
  }
  if (device->dropped)
    return;
  if (device->shape.width && event->type == EV_KEY && event->code >= BTN_LEFT &&
      event->code <= BTN_MIDDLE)
    device->pad->keys[event->code - BTN_LEFT] = event->value && send;
  if (event->type != EV_ABS)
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
    if (event->value >= 0 && finger->id != event->value) {
      finger->touching = false; /* its place says nothing of the old one's */
      touchpad_lift(device->pad, device->slot);
      if (finger->down) {
        finger_up(device->server, finger, device->slot);
        finger_forget(finger);
      }
    }
    finger->id = event->value;
    break;
  case ABS_MT_POSITION_X:
    finger->x = event->value;
    break;
  case ABS_MT_POSITION_Y:
    finger->y = event->value;
    break;
  case ABS_MT_PRESSURE: /* kept over a new tracking id, as the kernel does */
    finger->pressure = event->value;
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
    handle(device, &events[i], device->server->shown);
  return 0;
}

/* Keyboards, mice and touchpads */

struct device {
  struct server *server;
  struct wl_event_source *source;
  struct wl_list link;
  int fd, dx, dy;
  struct touch_device *touch; /* a touchpad's fingers, else NULL */
};

static void device_free(struct device *device) {
  if (device->touch) {
    touchpad_cancel(device->touch->pad);
    touchpad_destroy(device->touch->pad);
    free(device->touch);
  }
  wl_event_source_remove(device->source);
  wl_list_remove(&device->link);
  close(device->fd);
  free(device);
}

static void device_move(struct device *device) {
  if (device->dx || device->dy)
    pointer_motion(device->server, device->dx * device->server->pointer.speed,
                   device->dy * device->server->pointer.speed);
  device->dx = device->dy = 0;
}

static void device_event(struct device *device,
                         const struct input_event *event) {
  struct server *server = device->server;
  if (event->type == EV_SYN && event->code == SYN_DROPPED) {
    keyboard_release_all(server);
    pointer_release_all(server);
  } else if (event->type == EV_SYN && event->code == SYN_REPORT) {
    device_move(device);
    pointer_frame(server);
  } else if (event->type == EV_REL && event->code == REL_X) {
    device->dx += event->value;
  } else if (event->type == EV_REL && event->code == REL_Y) {
    device->dy += event->value;
  } else if (event->type == EV_REL && event->code == REL_WHEEL) {
    pointer_wheel(server, WL_POINTER_AXIS_VERTICAL_SCROLL, -event->value);
  } else if (event->type == EV_REL && event->code == REL_HWHEEL) {
    pointer_wheel(server, WL_POINTER_AXIS_HORIZONTAL_SCROLL, event->value);
  } else if (event->type == EV_KEY && event->code >= BTN_MOUSE &&
             event->code < BTN_JOYSTICK) {
    device_move(device);
    pointer_button(server, event->code, event->value != 0);
  } else if (event->type == EV_KEY && event->value != 2) {
    keyboard_key(server, event->code,
                 event->value != 0); /* 2: clients repeat */
  }
}

static int device_ready(int fd, uint32_t mask, void *data) {
  (void)mask;
  struct device *device = data;
  struct input_event events[64];
  const ssize_t size = read(fd, events, sizeof(events));
  if (size <= 0) {
    if (size < 0 && (errno == EAGAIN || errno == EINTR))
      return 0;
    keyboard_release_all(device->server); /* unplugged */
    pointer_release_all(device->server);
    device_free(device);
    return 0;
  }
  for (size_t i = 0; i < (size_t)size / sizeof(events[0]); i++)
    if (device->touch)
      handle(device->touch, &events[i], device->server->shown);
    else if (device->server->shown)
      device_event(device, &events[i]);
  return 0;
}

/* Takes the fd. */
static struct device *add_device(struct server *server, int fd) {
  struct device *device = calloc(1, sizeof(*device));
  if (device)
    device->source = wl_event_loop_add_fd(server->loop, fd, WL_EVENT_READABLE,
                                          device_ready, device);
  if (!device || !device->source) {
    free(device);
    close(fd);
    return NULL;
  }
  device->server = server;
  device->fd = fd;
  wl_list_insert(&server->devices, &device->link);
  return device;
}

bool server_add_device(struct server *server, int fd, bool keyboard,
                       bool mouse) {
  if (!add_device(server, fd))
    return false;
  add_capabilities(server, (keyboard ? WL_SEAT_CAPABILITY_KEYBOARD : 0) |
                               (mouse ? WL_SEAT_CAPABILITY_POINTER : 0));
  return true;
}

bool server_add_pad(struct server *server, int fd,
                    const struct touchpad *shape) {
  struct touch_device *touch =
      shape->width > 0 && shape->height > 0 ? calloc(1, sizeof(*touch)) : NULL;
  if (!touch) {
    close(fd);
    return false;
  }
  *touch = (struct touch_device){.server = server,
                                 .fd = fd,
                                 .pressure = shape->pressure,
                                 .pad = &touch->own,
                                 .shape = *shape};
  touch->own.on = true;
  touch->own.clickpad = shape->clickpad;
  const bool ready = touchpad_init(touch->pad, server);
  struct device *device = ready ? add_device(server, fd) : NULL;
  if (!device) {
    if (!ready)
      close(fd);
    touchpad_destroy(touch->pad);
    free(touch);
    return false;
  }
  device->touch = touch;
  ask_device(touch);
  return true;
}

void server_mouse_speed(struct server *server, int percent) {
  if (percent > 0)
    server->pointer.speed = percent / 100.0;
  if (server->menu.open)
    menu_draw(server);
}

void server_touchpad(struct server *server, bool on) {
  struct pad *pad = &server->pad;
  if (pad->on == on)
    return;
  if (server->touch_device)
    lift_all(server->touch_device); /* what is under way is the old mode's */
  if (!on)
    pointer_hide(server);
  pad->on = on;
  if (on) {
    add_capabilities(server, WL_SEAT_CAPABILITY_POINTER);
    pointer_motion(server, 0, 0); /* so it is seen where it is */
    pointer_frame(server);
  }
  if (server->menu.open)
    menu_draw(server);
}

void seat_drop(struct server *server) {
  seat_release_all(server);
  struct device *device, *next;
  wl_list_for_each_safe(device, next, &server->devices, link)
      device_free(device);
  struct touch_device *touch = server->touch_device;
  if (touch) {
    if (touch->source)
      wl_event_source_remove(touch->source);
    close(touch->fd);
    free(touch);
    server->touch_device = NULL;
  }
}

/* A finger that rests on a real touchpad starts anew: its place is in pixels of
 * the old size, and the next move would leap. */
void seat_resized(struct server *server) {
  struct device *device;
  wl_list_for_each(device, &server->devices, link) if (device->touch)
      touchpad_cancel(device->touch->pad);
}

void seat_release_all(struct server *server) {
  if (server->touch_device)
    lift_all(server->touch_device);
  struct device *device;
  wl_list_for_each(device, &server->devices, link) if (device->touch)
      lift_all(device->touch);
  osk_release(server);
  keyboard_release_all(server);
  pointer_release_all(server);
}

bool server_add_touch(struct server *server, int fd, int max_x, int max_y,
                      bool pressure) {
  struct touch_device *device =
      server->touch_device ? NULL : calloc(1, sizeof(*device));
  if (!device || max_x < 1 || max_y < 1) {
    free(device);
    return false;
  }
  *device = (struct touch_device){.server = server,
                                  .fd = fd,
                                  .max_x = max_x,
                                  .max_y = max_y,
                                  .pressure = pressure,
                                  .pad = &server->pad};
  ask_device(device); /* a finger can come down where the last one was */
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
  struct device *device, *next;
  wl_list_for_each_safe(device, next, &server->devices, link)
      device_free(device);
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

static bool missing(struct wl_resource *seat, uint32_t capability) {
  const struct server *server = wl_resource_get_user_data(seat);
  if (server->capabilities & capability)
    return false;
  wl_resource_post_error(seat, WL_SEAT_ERROR_MISSING_CAPABILITY,
                         "there is no such device");
  return true;
}

static void get_pointer(struct wl_client *client, struct wl_resource *resource,
                        uint32_t id) {
  if (!missing(resource, WL_SEAT_CAPABILITY_POINTER))
    pointer_get(client, resource, id);
}

static void get_keyboard(struct wl_client *client, struct wl_resource *resource,
                         uint32_t id) {
  if (!missing(resource, WL_SEAT_CAPABILITY_KEYBOARD))
    keyboard_get(client, resource, id);
}

static void seat_gone(struct wl_resource *resource) {
  wl_list_remove(wl_resource_get_link(resource));
}

static const struct wl_seat_interface seat_impl = {.get_pointer = get_pointer,
                                                   .get_keyboard = get_keyboard,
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
  struct server *server = data;
  wl_resource_set_implementation(resource, &seat_impl, server, seat_gone);
  wl_list_insert(&server->seats, wl_resource_get_link(resource));
  wl_seat_send_capabilities(resource, server->capabilities);
  if (version >= WL_SEAT_NAME_SINCE_VERSION)
    wl_seat_send_name(resource, "seat0");
}

void seat_init(struct server *server) {
  /* The phone's volume keys are a keyboard, with no keyboard plugged in. */
  server->capabilities = WL_SEAT_CAPABILITY_TOUCH | WL_SEAT_CAPABILITY_KEYBOARD;
  pointer_init(server);
  keyboard_init(server);
  wl_global_create(server->display, &wl_seat_interface, 7, server, seat_bind);
}
