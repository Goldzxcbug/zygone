/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Swipes, pinches and holds on a touchpad, or the touchscreen as one
 * (touchpad.c), for the client under the mouse. A nested KWin or wlroots takes
 * them as if they came from a laptop's touchpad. */
#include "internal.h"

#include <pointer-gestures-unstable-v1-server-protocol.h>

/* An object's user data says whether it was told of a begin: the server, or
 * NULL. Only those hear the rest, up to the end, wherever the mouse is by then
 * and even when the window is gone. */
#define FOR_EACH_BEGUN(r, server)                                              \
  wl_resource_for_each(                                                        \
      r, &(server)                                                             \
              ->gestures[(server)->gesture]) if (wl_resource_get_user_data(r))

void gestures_begin(const struct pad *pad, enum gesture gesture, int fingers) {
  struct server *server = pad->server;
  const struct surface *focus = server->pointer.focus;
  /* Another touchpad's, still under way: a finger that only rests there gives
   * way, a swipe or a pinch does not. */
  if (server->gesturing && server->gesture != GESTURE_HOLD)
    return;
  if (server->gesturing)
    gestures_end(server->gesturing, true);
  server->gesturing = pad;
  server->gesture = gesture;
  if (!focus)
    return;
  const uint32_t serial = wl_display_next_serial(server->display),
                 time = (uint32_t)now_ms(), count = (uint32_t)fingers;
  struct wl_resource *r;
  wl_resource_for_each(r, &server->gestures[gesture]) {
    if (wl_resource_get_client(r) != wl_resource_get_client(focus->resource))
      continue;
    wl_resource_set_user_data(r, server);
    if (gesture == GESTURE_SWIPE)
      zwp_pointer_gesture_swipe_v1_send_begin(r, serial, time, focus->resource,
                                              count);
    else if (gesture == GESTURE_PINCH)
      zwp_pointer_gesture_pinch_v1_send_begin(r, serial, time, focus->resource,
                                              count);
    else
      zwp_pointer_gesture_hold_v1_send_begin(r, serial, time, focus->resource,
                                             count);
  }
}

void gestures_update(const struct pad *pad, double dx, double dy, double scale,
                     double turned) {
  struct server *server = pad->server;
  if (server->gesturing != pad)
    return;
  const struct pointer *pointer = &server->pointer;
  const wl_fixed_t x = wl_fixed_from_double(dx / pointer->focus_scale),
                   y = wl_fixed_from_double(dy / pointer->focus_scale);
  const uint32_t time = (uint32_t)now_ms();
  struct wl_resource *r;
  FOR_EACH_BEGUN(r, server) {
    if (server->gesture == GESTURE_SWIPE)
      zwp_pointer_gesture_swipe_v1_send_update(r, time, x, y);
    else if (server->gesture == GESTURE_PINCH)
      zwp_pointer_gesture_pinch_v1_send_update(r, time, x, y,
                                               wl_fixed_from_double(scale),
                                               wl_fixed_from_double(turned));
  }
}

void gestures_end(const struct pad *pad, bool cancelled) {
  struct server *server = pad->server;
  if (server->gesturing != pad)
    return;
  server->gesturing = NULL;
  const uint32_t serial = wl_display_next_serial(server->display),
                 time = (uint32_t)now_ms();
  struct wl_resource *r;
  FOR_EACH_BEGUN(r, server) {
    wl_resource_set_user_data(r, NULL);
    if (server->gesture == GESTURE_SWIPE)
      zwp_pointer_gesture_swipe_v1_send_end(r, serial, time, cancelled);
    else if (server->gesture == GESTURE_PINCH)
      zwp_pointer_gesture_pinch_v1_send_end(r, serial, time, cancelled);
    else
      zwp_pointer_gesture_hold_v1_send_end(r, serial, time, cancelled);
  }
}

static void destroy_resource(struct wl_client *client,
                             struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static const struct zwp_pointer_gesture_swipe_v1_interface swipe_impl = {
    .destroy = destroy_resource};
static const struct zwp_pointer_gesture_pinch_v1_interface pinch_impl = {
    .destroy = destroy_resource};
static const struct zwp_pointer_gesture_hold_v1_interface hold_impl = {
    .destroy = destroy_resource};

static void gone(struct wl_resource *resource) {
  wl_list_remove(wl_resource_get_link(resource));
}

/* There is one seat, so every wl_pointer is the same pointer, and an object
 * may outlive the one it was made with. */
static void add(struct wl_client *client, struct wl_resource *manager,
                uint32_t id, enum gesture gesture,
                const struct wl_interface *interface,
                const void *implementation) {
  struct server *server = wl_resource_get_user_data(manager);
  struct wl_resource *r = wl_resource_create(
      client, interface, wl_resource_get_version(manager), id);
  if (!r) {
    wl_resource_post_no_memory(manager);
    return;
  }
  wl_resource_set_implementation(r, implementation, NULL, gone);
  wl_list_insert(&server->gestures[gesture], wl_resource_get_link(r));
}

static void get_swipe(struct wl_client *client, struct wl_resource *manager,
                      uint32_t id, struct wl_resource *pointer) {
  (void)pointer;
  add(client, manager, id, GESTURE_SWIPE,
      &zwp_pointer_gesture_swipe_v1_interface, &swipe_impl);
}

static void get_pinch(struct wl_client *client, struct wl_resource *manager,
                      uint32_t id, struct wl_resource *pointer) {
  (void)pointer;
  add(client, manager, id, GESTURE_PINCH,
      &zwp_pointer_gesture_pinch_v1_interface, &pinch_impl);
}

static void get_hold(struct wl_client *client, struct wl_resource *manager,
                     uint32_t id, struct wl_resource *pointer) {
  (void)pointer;
  add(client, manager, id, GESTURE_HOLD, &zwp_pointer_gesture_hold_v1_interface,
      &hold_impl);
}

static const struct zwp_pointer_gestures_v1_interface gestures_impl = {
    .get_swipe_gesture = get_swipe,
    .get_pinch_gesture = get_pinch,
    .release = destroy_resource,
    .get_hold_gesture = get_hold};

static void gestures_bind(struct wl_client *client, void *data,
                          uint32_t version, uint32_t id) {
  struct wl_resource *resource = wl_resource_create(
      client, &zwp_pointer_gestures_v1_interface, (int)version, id);
  if (resource)
    wl_resource_set_implementation(resource, &gestures_impl, data, NULL);
  else
    wl_client_post_no_memory(client);
}

void gestures_init(struct server *server) {
  for (int i = 0; i < GESTURES; i++)
    wl_list_init(&server->gestures[i]);
  wl_global_create(server->display, &zwp_pointer_gestures_v1_interface, 3,
                   server, gestures_bind);
}
