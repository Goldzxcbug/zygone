/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

static void output_release(struct wl_client *client,
                           struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static const struct wl_output_interface output_impl = {.release =
                                                           output_release};

static void output_bind(struct wl_client *client, void *data, uint32_t version,
                        uint32_t id) {
  const struct panel *panel = ((struct server *)data)->panel;
  struct wl_resource *resource =
      wl_resource_create(client, &wl_output_interface, (int)version, id);
  if (!resource) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &output_impl, data, NULL);
  /* The size in mm is the phone's real one. Desktops pick their scale from it.
   */
  wl_output_send_geometry(resource, 0, 0, panel->width_mm, panel->height_mm,
                          WL_OUTPUT_SUBPIXEL_UNKNOWN, "Zygone", "panel",
                          WL_OUTPUT_TRANSFORM_NORMAL);
  wl_output_send_mode(resource,
                      WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED,
                      panel->width, panel->height, panel->hz * 1000);
  if (version >= WL_OUTPUT_SCALE_SINCE_VERSION)
    wl_output_send_scale(resource, 1);
  if (version >= WL_OUTPUT_NAME_SINCE_VERSION)
    wl_output_send_name(resource, "ZYGONE-1");
  if (version >= WL_OUTPUT_DONE_SINCE_VERSION)
    wl_output_send_done(resource);
}

void output_init(struct server *server) {
  wl_global_create(server->display, &wl_output_interface, 4, server,
                   output_bind);
}
