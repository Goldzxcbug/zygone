/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Copy and paste between the guest's clients, wl_data_device_manager. foot
 * does not start without it. The server only passes the mime types and the
 * pipe along: the bytes go from client to client.
 *
 * Drag and drop is not here. Each window has the whole panel, so a drag from
 * one client has no other window to land on, and a desktop drags between its
 * own windows without us. A source given to start_drag is cancelled at once. */
#include "internal.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_MIME 256 /* bytes of one mime type, with its end */
#define MAX_MIMES 64 /* of one source. Xwayland passes on what X apps offer */
/* Of one client that hear of a selection, the newest. One is enough. A client
 * that leaves hands the keyboard from each of its windows to the next, and
 * thousands of windows times thousands of devices are millions of offers. */
#define MAX_DEVICES 16
#define ALL_ACTIONS                                                            \
  (WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY |                                    \
   WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE |                                    \
   WL_DATA_DEVICE_MANAGER_DND_ACTION_ASK)

struct data_source {
  struct server *server;
  struct wl_resource *resource;
  struct wl_array mimes; /* each ends in a 0 */
  int count;
  bool used, actions_set;
  struct wl_list offers; /* wl_data_offer resources that read from it */
};

#define FOR_EACH_MIME(m, source)                                               \
  for (const char *m = (source)->mimes.data;                                   \
       m < (const char *)(source)->mimes.data + (source)->mimes.size;          \
       m += strlen(m) + 1)

static void destroy_resource(struct wl_client *client,
                             struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static void unlink_resource(struct wl_resource *resource) {
  wl_list_remove(wl_resource_get_link(resource));
}

/* wl_data_offer. Its data is the source, NULL once that is gone or no longer
 * the selection: a receive then gets nothing. */

static void offer_accept(struct wl_client *client, struct wl_resource *resource,
                         uint32_t serial, const char *mime) {
  (void)client;
  (void)resource;
  (void)serial;
  (void)mime; /* for drag and drop only */
}

static void offer_receive(struct wl_client *client,
                          struct wl_resource *resource, const char *mime,
                          int32_t fd) {
  (void)client;
  const struct data_source *source = wl_resource_get_user_data(resource);
  if (source)
    FOR_EACH_MIME(m, source) {
      if (!strcmp(m, mime)) {
        wl_data_source_send_send(source->resource, mime, fd); /* sends a dup */
        break;
      }
    }
  close(fd);
}

/* Every offer here is a selection's, and these two are for drag and drop. */
static void offer_finish(struct wl_client *client,
                         struct wl_resource *resource) {
  (void)client;
  wl_resource_post_error(resource, WL_DATA_OFFER_ERROR_INVALID_FINISH,
                         "finish on a selection");
}

static void offer_set_actions(struct wl_client *client,
                              struct wl_resource *resource, uint32_t actions,
                              uint32_t preferred) {
  (void)client;
  (void)actions;
  (void)preferred;
  wl_resource_post_error(resource, WL_DATA_OFFER_ERROR_INVALID_OFFER,
                         "set_actions on a selection");
}

static const struct wl_data_offer_interface offer_impl = {
    .accept = offer_accept,
    .receive = offer_receive,
    .destroy = destroy_resource,
    .finish = offer_finish,
    .set_actions = offer_set_actions};

static void forget_offers(struct data_source *source) {
  struct wl_resource *offer, *next;
  wl_resource_for_each_safe(offer, next, &source->offers) {
    wl_resource_set_user_data(offer, NULL);
    wl_list_remove(wl_resource_get_link(offer));
    wl_list_init(wl_resource_get_link(offer)); /* for unlink_resource */
  }
}

/* A new offer for the selection, or NULL when there is none. */
static void offer_to(struct data_source *source, struct wl_resource *device) {
  struct wl_resource *offer = NULL;
  if (source) {
    offer = wl_resource_create(wl_resource_get_client(device),
                               &wl_data_offer_interface,
                               wl_resource_get_version(device), 0);
    if (!offer) {
      wl_resource_post_no_memory(device);
      return;
    }
    wl_resource_set_implementation(offer, &offer_impl, source, unlink_resource);
    wl_list_insert(&source->offers, wl_resource_get_link(offer));
    wl_data_device_send_data_offer(device, offer);
    FOR_EACH_MIME(m, source) wl_data_offer_send_offer(offer, m);
  }
  wl_data_device_send_selection(device, offer);
}

void data_send_selection(struct server *server) {
  if (!server->keyboard.focus)
    return;
  const struct wl_client *client =
      wl_resource_get_client(server->keyboard.focus->resource);
  struct wl_resource *device;
  int heard = 0;
  wl_resource_for_each(device, &server->data_devices) {
    if (wl_resource_get_client(device) == client && heard++ < MAX_DEVICES)
      offer_to(server->selection, device);
  }
}

static void set_selection_to(struct server *server,
                             struct data_source *source) {
  struct data_source *old = server->selection;
  if (old == source)
    return;
  server->selection = source;
  if (old) {
    forget_offers(old);
    wl_data_source_send_cancelled(old->resource);
  }
  data_send_selection(server);
}

/* wl_data_source */

static void source_offer(struct wl_client *client, struct wl_resource *resource,
                         const char *mime) {
  (void)client;
  struct data_source *source = wl_resource_get_user_data(resource);
  const size_t length = strlen(mime) + 1;
  /* No error in the protocol fits, and ending Xwayland for one target of an X
   * app too many would end the desktop. Those are not offered. */
  if (source->count >= MAX_MIMES || length > MAX_MIME)
    return;
  char *copy = wl_array_add(&source->mimes, length);
  if (!copy) {
    wl_resource_post_no_memory(resource);
    return;
  }
  memcpy(copy, mime, length);
  source->count++;
}

static void source_set_actions(struct wl_client *client,
                               struct wl_resource *resource, uint32_t actions) {
  (void)client;
  struct data_source *source = wl_resource_get_user_data(resource);
  if (source->actions_set || actions & ~ALL_ACTIONS)
    wl_resource_post_error(resource, WL_DATA_SOURCE_ERROR_INVALID_ACTION_MASK,
                           "actions set twice, or unknown ones");
  else if (source->used)
    wl_resource_post_error(resource, WL_DATA_SOURCE_ERROR_INVALID_SOURCE,
                           "actions on a source in use");
  else
    source->actions_set = true;
}

static const struct wl_data_source_interface source_impl = {
    .offer = source_offer,
    .destroy = destroy_resource,
    .set_actions = source_set_actions};

static void source_gone(struct wl_resource *resource) {
  struct data_source *source = wl_resource_get_user_data(resource);
  forget_offers(source);
  if (source->server->selection == source) {
    source->server->selection = NULL;
    data_send_selection(source->server);
  }
  wl_array_release(&source->mimes);
  free(source);
}

/* wl_data_device */

/* A source is for one selection or one drag, once. */
static bool take(struct wl_resource *device, struct data_source *source) {
  if (source->used) {
    wl_resource_post_error(device, WL_DATA_DEVICE_ERROR_USED_SOURCE,
                           "the source was used already");
    return false;
  }
  source->used = true;
  return true;
}

/* The origin, the icon and the serial do not matter for a drag that never
 * starts. A drag without a source stays in its client, which carries it. */
static void device_start_drag(struct wl_client *client,
                              struct wl_resource *device,
                              struct wl_resource *source_resource,
                              struct wl_resource *origin,
                              struct wl_resource *icon, uint32_t serial) {
  (void)client;
  (void)origin;
  (void)icon;
  (void)serial;
  struct data_source *source =
      source_resource ? wl_resource_get_user_data(source_resource) : NULL;
  if (!source || !take(device, source))
    return;
  /* Older sources hear it only when replaced, says the protocol. */
  if (wl_resource_get_version(source_resource) >=
      WL_DATA_SOURCE_ACTION_SINCE_VERSION)
    wl_data_source_send_cancelled(source_resource);
}

/* shortcut: any serial is taken, so a client without the keyboard can set the
 * selection too, as wl-copy does. Check it if a guest abuses that. */
static void device_set_selection(struct wl_client *client,
                                 struct wl_resource *device,
                                 struct wl_resource *source_resource,
                                 uint32_t serial) {
  (void)client;
  (void)serial;
  struct data_source *source =
      source_resource ? wl_resource_get_user_data(source_resource) : NULL;
  if (source && source->actions_set) {
    wl_resource_post_error(source_resource, WL_DATA_SOURCE_ERROR_INVALID_SOURCE,
                           "a drag source as the selection");
    return;
  }
  if (source && !take(device, source))
    return;
  set_selection_to(wl_resource_get_user_data(device), source);
}

static const struct wl_data_device_interface device_impl = {
    .start_drag = device_start_drag,
    .set_selection = device_set_selection,
    .release = destroy_resource};

/* wl_data_device_manager */

static void create_data_source(struct wl_client *client,
                               struct wl_resource *manager, uint32_t id) {
  struct data_source *source = calloc(1, sizeof(*source));
  struct wl_resource *resource =
      source ? wl_resource_create(client, &wl_data_source_interface,
                                  wl_resource_get_version(manager), id)
             : NULL;
  if (!resource) {
    free(source);
    wl_client_post_no_memory(client);
    return;
  }
  source->server = wl_resource_get_user_data(manager);
  source->resource = resource;
  wl_array_init(&source->mimes);
  wl_list_init(&source->offers);
  wl_resource_set_implementation(resource, &source_impl, source, source_gone);
}

/* There is one seat, so which one does not matter. */
static void get_data_device(struct wl_client *client,
                            struct wl_resource *manager, uint32_t id,
                            struct wl_resource *seat) {
  (void)seat;
  struct server *server = wl_resource_get_user_data(manager);
  struct wl_resource *device = wl_resource_create(
      client, &wl_data_device_interface, wl_resource_get_version(manager), id);
  if (!device) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(device, &device_impl, server, unlink_resource);
  wl_list_insert(&server->data_devices, wl_resource_get_link(device));
  /* It may have the keyboard already, and would not hear of the selection
   * until it lost it and got it back. */
  if (server->keyboard.focus &&
      wl_resource_get_client(server->keyboard.focus->resource) == client)
    offer_to(server->selection, device);
}

static const struct wl_data_device_manager_interface manager_impl = {
    .create_data_source = create_data_source,
    .get_data_device = get_data_device};

static void manager_bind(struct wl_client *client, void *data, uint32_t version,
                         uint32_t id) {
  struct wl_resource *resource = wl_resource_create(
      client, &wl_data_device_manager_interface, (int)version, id);
  if (resource)
    wl_resource_set_implementation(resource, &manager_impl, data, NULL);
  else
    wl_client_post_no_memory(client);
}

void data_init(struct server *server) {
  wl_list_init(&server->data_devices);
  wl_global_create(server->display, &wl_data_device_manager_interface, 3,
                   server, manager_bind);
}
