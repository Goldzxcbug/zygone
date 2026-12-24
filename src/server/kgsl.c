/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* When is a client's picture finished? Most kernel drivers put a fence on the
 * buffer. Adreno's, kgsl, does not, and leaves it to programs to pass fences
 * on. Nested desktops do not.
 *
 * But kgsl numbers the jobs of each context, and makes a fence for any number.
 * It only tells the program itself, which means: the open file. Root can
 * borrow that one, and then this asks in the client's name. */
#include "internal.h"

#include <linux/sync_file.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <unistd.h>

/* kgsl has about 810 for the whole phone, and gives out the lowest free one. */
#define MAX_CONTEXT_ID 512
#define MAX_CONTEXTS 16 /* of one program */

/* linux/msm_kgsl.h */
struct kgsl_cmdstream_readtimestamp_ctxtid {
  unsigned int context_id, type, timestamp;
};
struct kgsl_timestamp_event {
  int type;
  unsigned int timestamp, context_id;
  void *priv;
  size_t len;
};
#define IOCTL_KGSL_CMDSTREAM_READTIMESTAMP_CTXTID                              \
  _IOWR(0x09, 0x16, struct kgsl_cmdstream_readtimestamp_ctxtid)
#define IOCTL_KGSL_TIMESTAMP_EVENT                                             \
  _IOWR(0x09, 0x33, struct kgsl_timestamp_event)
enum { KGSL_TIMESTAMP_RETIRED = 2, KGSL_TIMESTAMP_QUEUED = 3 };
#define KGSL_TIMESTAMP_EVENT_FENCE 2

struct gpu_user {
  struct wl_list link;
  struct wl_client *client;
  struct wl_listener gone;
  pid_t pid;
  int fd; /* -1 until root brings it */
  unsigned int contexts[MAX_CONTEXTS];
  int count;
};

static bool read_timestamp(const struct gpu_user *user, unsigned int context,
                           unsigned int type, unsigned int *timestamp) {
  struct kgsl_cmdstream_readtimestamp_ctxtid args = {.context_id = context,
                                                     .type = type};
  if (ioctl(user->fd, IOCTL_KGSL_CMDSTREAM_READTIMESTAMP_CTXTID, &args) < 0)
    return false;
  *timestamp = args.timestamp;
  return true;
}

/* Nothing lists them, but kgsl refuses those of other programs. */
static void find_contexts(struct gpu_user *user) {
  unsigned int ignored;
  user->count = 0;
  for (unsigned int id = 1; id < MAX_CONTEXT_ID && user->count < MAX_CONTEXTS;
       id++)
    if (read_timestamp(user, id, KGSL_TIMESTAMP_QUEUED, &ignored))
      user->contexts[user->count++] = id;
}

static struct gpu_user *find(const struct server *server,
                             const struct wl_client *client) {
  struct gpu_user *user;
  wl_list_for_each(user, &server->gpu_users,
                   link) if (user->client == client) return user;
  return NULL;
}

static void user_gone(struct wl_listener *listener, void *data) {
  (void)data;
  struct gpu_user *user = wl_container_of(listener, user, gone);
  wl_list_remove(&user->link);
  wl_list_remove(&user->gone.link);
  if (user->fd >= 0)
    close(user->fd);
  free(user);
}

void kgsl_meet(struct server *server, struct wl_client *client) {
  struct gpu_user *user = find(server, client);
  if (user) {
    /* New buffers can mean a new context that draws into them. */
    if (user->fd >= 0)
      find_contexts(user);
    return;
  }
  if (!server->events.gpu_user || !(user = calloc(1, sizeof(*user))))
    return;
  user->client = client;
  user->fd = -1;
  wl_client_get_credentials(client, &user->pid, NULL, NULL);
  user->gone.notify = user_gone;
  wl_client_add_destroy_listener(client, &user->gone);
  wl_list_insert(&server->gpu_users, &user->link);
  server->events.gpu_user(server->events.data, user->pid);
}

void server_add_gpu(struct server *server, int pid, int fd) {
  struct gpu_user *user;
  wl_list_for_each(user, &server->gpu_users, link) {
    if (user->pid == pid && user->fd < 0) {
      user->fd = fd;
      find_contexts(user);
      return;
    }
  }
  close(fd); /* that client has left */
}

/* One fence for both. */
static int merge(int a, int b) {
  if (a < 0)
    return b;
  struct sync_merge_data args = {.name = "zygone", .fd2 = b};
  const bool merged = ioctl(a, SYNC_IOC_MERGE, &args) == 0;
  close(a);
  if (merged)
    close(b);
  return merged ? args.fence : b;
}

bool kgsl_fence(const struct server *server, const struct wl_client *client,
                int *fence) {
  const struct gpu_user *user = find(server, client);
  if (!user || user->fd < 0 || user->count == 0)
    return false;
  *fence = -1;
  for (int i = 0; i < user->count; i++) {
    const unsigned int context = user->contexts[i];
    unsigned int queued, retired;
    if (!read_timestamp(user, context, KGSL_TIMESTAMP_QUEUED, &queued) ||
        !read_timestamp(user, context, KGSL_TIMESTAMP_RETIRED, &retired) ||
        queued == retired)
      continue;
    int one = -1;
    struct kgsl_timestamp_event args = {.type = KGSL_TIMESTAMP_EVENT_FENCE,
                                        .timestamp = queued,
                                        .context_id = context,
                                        .priv = &one,
                                        .len = sizeof(one)};
    if (ioctl(user->fd, IOCTL_KGSL_TIMESTAMP_EVENT, &args) == 0 && one >= 0)
      *fence = merge(*fence, one);
  }
  return true;
}
