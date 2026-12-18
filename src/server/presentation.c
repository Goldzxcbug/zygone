/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Tells a client that its picture is on its way to the panel, and how often
 * the panel shows one. A nested KWin takes the panel for a 60 Hz one without
 * it, and from 6.6 on does not start. */
#include "internal.h"

#include <presentation-time-server-protocol.h>
#include <stdio.h>
#include <time.h>

static void destroy_resource(struct wl_client *client,
                             struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static void feedback_gone(struct wl_resource *resource) {
  wl_list_remove(wl_resource_get_link(resource));
}

/* When Android puts a picture on the panel is known, but a client that waits
 * for that before it draws the next one gets every second refresh: nested KWin
 * made 37 pictures a second so, and 79 with the answer at once. So this says
 * when the picture was handed to Android, as a frame callback does. */
void feedbacks_presented(struct server *server, struct wl_list *feedbacks,
                         bool zero_copy) {
  struct wl_resource *feedback, *next;
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  wl_resource_for_each_safe(feedback, next, feedbacks) {
    wp_presentation_feedback_send_presented(
        feedback, (uint32_t)((uint64_t)now.tv_sec >> 32), (uint32_t)now.tv_sec,
        (uint32_t)now.tv_nsec, (uint32_t)(1000000000 / server->panel->hz), 0, 0,
        WP_PRESENTATION_FEEDBACK_KIND_VSYNC |
            (zero_copy ? WP_PRESENTATION_FEEDBACK_KIND_ZERO_COPY : 0));
    wl_resource_destroy(feedback);
  }
}

void feedbacks_discarded(struct wl_list *feedbacks) {
  if (!wl_list_empty(feedbacks))
    fprintf(stderr, "ZD %lld discarded %d\n", ({
              struct timespec n;
              clock_gettime(CLOCK_MONOTONIC, &n);
              (long long)n.tv_sec * 1000 + n.tv_nsec / 1000000;
            }),
            wl_list_length(feedbacks));
  struct wl_resource *feedback, *next;
  wl_resource_for_each_safe(feedback, next, feedbacks) {
    wp_presentation_feedback_send_discarded(feedback);
    wl_resource_destroy(feedback);
  }
}

static void presentation_feedback(struct wl_client *client,
                                  struct wl_resource *resource,
                                  struct wl_resource *surface_resource,
                                  uint32_t id) {
  struct surface *surface = wl_resource_get_user_data(surface_resource);
  struct wl_resource *feedback =
      wl_resource_create(client, &wp_presentation_feedback_interface, 1, id);
  if (!feedback) {
    wl_resource_post_no_memory(resource);
    return;
  }
  wl_resource_set_implementation(feedback, NULL, NULL, feedback_gone);
  wl_list_insert(surface->pending.feedbacks.prev,
                 wl_resource_get_link(feedback));
}

static const struct wp_presentation_interface presentation_impl = {
    .destroy = destroy_resource, .feedback = presentation_feedback};

static void presentation_bind(struct wl_client *client, void *data,
                              uint32_t version, uint32_t id) {
  struct wl_resource *resource =
      wl_resource_create(client, &wp_presentation_interface, (int)version, id);
  if (!resource) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &presentation_impl, data, NULL);
  wp_presentation_send_clock_id(resource, CLOCK_MONOTONIC);
}

void presentation_init(struct server *server) {
  wl_global_create(server->display, &wp_presentation_interface, 1, server,
                   presentation_bind);
}
