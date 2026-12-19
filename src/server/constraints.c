/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Pointer locks and confinements. A nested KWin does not start without them
 * from 6.5 on. The protocol lets a compositor never turn one on.
 *
 * shortcut: never locked or confined, so the mouse stays free. Turn them on
 * when a game or a nested desktop needs the mouse held. */
#include "internal.h"

#include <pointer-constraints-unstable-v1-server-protocol.h>

static void destroy_resource(struct wl_client *client,
                             struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static void constraint_free(struct wl_resource *resource) {
  struct surface *surface = wl_resource_get_user_data(resource);
  if (surface)
    surface->constraint = NULL;
}

static void set_region(struct wl_client *client, struct wl_resource *resource,
                       struct wl_resource *region) {
  (void)client;
  (void)resource;
  (void)region;
}

static void set_hint(struct wl_client *client, struct wl_resource *resource,
                     wl_fixed_t x, wl_fixed_t y) {
  (void)client;
  (void)resource;
  (void)x;
  (void)y;
}

static const struct zwp_locked_pointer_v1_interface locked_impl = {
    .destroy = destroy_resource,
    .set_cursor_position_hint = set_hint,
    .set_region = set_region};

static const struct zwp_confined_pointer_v1_interface confined_impl = {
    .destroy = destroy_resource, .set_region = set_region};

/* There is one seat, so every wl_pointer is the same pointer, and a surface
 * has one constraint at most. */
static void constrain(struct wl_client *client, struct wl_resource *resource,
                      uint32_t id, struct wl_resource *surface_resource,
                      const struct wl_interface *interface,
                      const void *implementation) {
  struct surface *surface = wl_resource_get_user_data(surface_resource);
  if (surface->constraint) {
    wl_resource_post_error(resource,
                           ZWP_POINTER_CONSTRAINTS_V1_ERROR_ALREADY_CONSTRAINED,
                           "the surface has a lock or confinement");
    return;
  }
  struct wl_resource *constraint = wl_resource_create(client, interface, 1, id);
  if (!constraint) {
    wl_resource_post_no_memory(resource);
    return;
  }
  wl_resource_set_implementation(constraint, implementation, surface,
                                 constraint_free);
  surface->constraint = constraint;
}

static void lock(struct wl_client *client, struct wl_resource *resource,
                 uint32_t id, struct wl_resource *surface,
                 struct wl_resource *pointer, struct wl_resource *region,
                 uint32_t lifetime) {
  (void)pointer;
  (void)region;
  (void)lifetime;
  constrain(client, resource, id, surface, &zwp_locked_pointer_v1_interface,
            &locked_impl);
}

static void confine(struct wl_client *client, struct wl_resource *resource,
                    uint32_t id, struct wl_resource *surface,
                    struct wl_resource *pointer, struct wl_resource *region,
                    uint32_t lifetime) {
  (void)pointer;
  (void)region;
  (void)lifetime;
  constrain(client, resource, id, surface, &zwp_confined_pointer_v1_interface,
            &confined_impl);
}

static const struct zwp_pointer_constraints_v1_interface constraints_impl = {
    .destroy = destroy_resource,
    .lock_pointer = lock,
    .confine_pointer = confine};

static void constraints_bind(struct wl_client *client, void *data,
                             uint32_t version, uint32_t id) {
  struct wl_resource *resource = wl_resource_create(
      client, &zwp_pointer_constraints_v1_interface, (int)version, id);
  if (resource)
    wl_resource_set_implementation(resource, &constraints_impl, data, NULL);
  else
    wl_client_post_no_memory(client);
}

void constraints_init(struct server *server) {
  wl_global_create(server->display, &zwp_pointer_constraints_v1_interface, 1,
                   server, constraints_bind);
}
