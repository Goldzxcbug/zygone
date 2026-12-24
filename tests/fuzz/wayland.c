/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* One to three clients that send the server anything, while fingers, mice, the
 * clock and the panel do as they like.
 *
 * An input is 8 bytes for the world and then steps of 12 bytes: what, who, and
 * ten arguments. A step that cannot be done is skipped, so every input is a
 * valid one. The requests come from libwayland's own tables, so none is
 * forgotten: a new protocol only needs its line in globals[]. */
#include "fuzz.h"

#include <errno.h>
#include <fcntl.h>
#include <fractional-scale-v1-server-protocol.h>
#include <linux-dmabuf-server-protocol.h>
#include <linux/input.h>
#include <pointer-constraints-unstable-v1-server-protocol.h>
#include <pointer-gestures-unstable-v1-server-protocol.h>
#include <presentation-time-server-protocol.h>
#include <signal.h>
#include <single-pixel-buffer-v1-server-protocol.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>
#include <viewporter-server-protocol.h>
#include <xdg-shell-server-protocol.h>

#define HEAD_BYTES WORLD_BYTES
#ifndef STEP_BYTES /* bytes.c and input.c take this file in, less its end */
#define STEP_BYTES 12
#include "steps.h"
#endif

static const struct wl_interface *const globals[] = {
    &wl_compositor_interface,
    &wl_subcompositor_interface,
    &wl_shm_interface,
    &wl_seat_interface,
    &wl_output_interface,
    &xdg_wm_base_interface,
    &zwp_linux_dmabuf_v1_interface,
    &wp_presentation_interface,
    &wp_viewporter_interface,
    &wp_fractional_scale_manager_v1_interface,
    &wp_single_pixel_buffer_manager_v1_interface,
    &zwp_pointer_constraints_v1_interface,
    &zwp_pointer_gestures_v1_interface,
    &wl_data_device_manager_interface};
#define GLOBALS (int)(sizeof(globals) / sizeof(globals[0]))

/* Every request of every interface that can be reached from those. */
static struct {
  const struct wl_interface *interface;
  int opcode;
} requests[256];
static int request_count;

#define CLIENTS 3
#define OBJECTS 1024
#define THEIRS 0xff000000u /* the first number the server gives */

struct object {
  const struct wl_interface *interface; /* NULL: the number is free */
  int version;
  bool gone;     /* destroyed, and the server has not said so yet */
  bool attached; /* a wl_buffer, since the server last ran */
  ino_t file;    /* a wl_buffer's dma-buf */
};

static struct client {
  int fd; /* -1: it is not there */
  int lives;
  bool deaf; /* it does not read */
  uint32_t version;
  uint32_t names[GLOBALS];           /* the registry's, 0: not seen */
  struct object objects[2][OBJECTS]; /* its own numbers, and the server's */
  int memory[8], memories;           /* what it can cut short */
} clients[CLIENTS];

struct message {
  uint32_t words[1024];
  size_t count;
  int fds[4], fd_count;
};

static struct object *object(struct client *c, uint32_t id) {
  const bool theirs = id >= THEIRS;
  const uint32_t at = theirs ? id - THEIRS : id;
  return at < OBJECTS ? &c->objects[theirs][at] : NULL;
}

/* Messages */

static FILE *wire; /* what the first client sent, for bytes.c's seeds */
static bool quiet; /* but not what bytes.c sends itself */

static void put(struct message *m, uint32_t word) {
  if (m->count < 1000)
    m->words[m->count++] = word;
}

static void put_bytes(struct message *m, const void *bytes, size_t size) {
  put(m, (uint32_t)size);
  const size_t words = (size + 3) / 4;
  if (m->count + words > 1000)
    return;
  m->words[m->count + words - (words > 0)] = 0;
  memcpy(&m->words[m->count], bytes, size);
  m->count += words;
}

static void put_fd(struct message *m, int fd) {
  if (m->fd_count < 4)
    m->fds[m->fd_count++] = fd;
  else
    close(fd);
}

static void hang_up(struct client *c) {
  if (c->fd >= 0)
    close(c->fd);
  while (c->memories)
    close(c->memory[--c->memories]);
  const int lives = c->lives;
  memset(c, 0, sizeof(*c));
  c->lives = lives;
  c->fd = -1;
}

static void send_bytes(struct client *c, const void *bytes, size_t size,
                       const int *fds, int fd_count) {
  union {
    char bytes[CMSG_SPACE(4 * sizeof(int))];
    struct cmsghdr align;
  } control = {{0}};
  struct iovec iov = {(void *)bytes, size};
  struct msghdr message = {.msg_iov = &iov, .msg_iovlen = 1};
  if (fd_count) {
    message.msg_control = &control;
    message.msg_controllen = CMSG_SPACE((size_t)fd_count * sizeof(int));
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN((size_t)fd_count * sizeof(int));
    memcpy(CMSG_DATA(header), fds, (size_t)fd_count * sizeof(int));
  }
  if (c->fd >= 0 && size)
    sendmsg(c->fd, &message, MSG_NOSIGNAL | MSG_DONTWAIT);
  if (wire && !quiet && c == &clients[0] && c->lives == 1 && c->fd >= 0 &&
      size && size < 4096) {
    const int file = !fd_count ? 0 : shim_is_dmabuf(fds[0]) ? 13 : 3;
    fputc((int)size & 0xff, wire);
    fputc((int)size >> 8 | file << 4, wire);
    fwrite(bytes, 1, size, wire);
  }
  for (int i = 0; i < fd_count; i++)
    close(fds[i]);
}

static void send_message(struct client *c, uint32_t id, int opcode,
                         struct message *m) {
  m->words[0] = id;
  m->words[1] = (uint32_t)(m->count * 4) << 16 | (uint32_t)opcode;
  send_bytes(c, m->words, m->count * 4, m->fds, m->fd_count);
}

/* Objects */

static uint32_t object_new(struct client *c,
                           const struct wl_interface *interface, int version) {
  for (uint32_t id = 2; id < OBJECTS; id++)
    if (!c->objects[0][id].interface) {
      c->objects[0][id] =
          (struct object){.interface = interface, .version = version};
      return id;
    }
  return 0;
}

/* The nth newest that is there, or that is gone, 0 if there is none. */
static uint32_t object_find(struct client *c,
                            const struct wl_interface *interface, int nth,
                            bool gone) {
  uint32_t found[64];
  int count = 0;
  for (int theirs = 1; theirs >= 0; theirs--)
    for (int i = OBJECTS - 1; i > 0 - theirs && count < 64; i--) {
      const struct object *o = &c->objects[theirs][i];
      if (o->interface && (!interface || o->interface == interface) &&
          o->gone == gone)
        found[count++] = (uint32_t)i + (theirs ? THEIRS : 0);
    }
  return count ? found[nth % count] : 0;
}

static uint32_t object_make(struct client *c,
                            const struct wl_interface *interface, int depth);
static uint32_t request(struct client *c, uint32_t id,
                        const struct wl_interface *interface, int opcode,
                        const uint8_t *args, int depth);

/* The object that a byte means: mostly one that fits. */
static uint32_t object_pick(struct client *c,
                            const struct wl_interface *interface, uint8_t which,
                            bool may_be_null, int depth) {
  uint32_t id = 0;
  if (which >= 0xf8)
    return which == 0xf8 ? 0 : which == 0xf9 ? 1 : THEIRS + which;
  if (which >= 0xf0)
    return object_find(c, NULL, which & 7, which & 1);
  if (which >= 0xe8 && (id = object_find(c, interface, which & 7, true)))
    return id;
  if (which >= 0xe0 && may_be_null)
    return 0;
  if (which >= 0xc0)
    return object_make(c, interface, depth + 1);
  id = object_find(c, interface, which, false);
  return id || may_be_null ? id : object_make(c, interface, depth + 1);
}

/* Arguments */

static int32_t number(uint8_t byte) {
  static const int32_t edges[] = {INT32_MAX,
                                  INT32_MIN,
                                  -1,
                                  INT32_MAX - 1,
                                  INT32_MIN + 1,
                                  1 << 20,
                                  (1 << 20) + 1,
                                  -(1 << 20),
                                  1 << 21,
                                  1 << 22,
                                  1 << 23,
                                  -(1 << 23),
                                  1 << 24,
                                  1 << 26,
                                  1 << 28,
                                  1 << 30,
                                  -(1 << 30),
                                  16384,
                                  16385,
                                  32768,
                                  65535,
                                  65536,
                                  0x34325258,
                                  0x34325241,
                                  255,
                                  256,
                                  257,
                                  384,
                                  512,
                                  1000,
                                  1024,
                                  4096,
                                  4097,
                                  -4096,
                                  -4097,
                                  8192,
                                  128,
                                  -2,
                                  -8,
                                  -64,
                                  0xffff,
                                  0x10000000,
                                  0xffffff,
                                  (int)0xff000000};
  const int count = sizeof(edges) / sizeof(edges[0]);
  return byte < 128           ? byte
         : byte < 128 + count ? edges[byte - 128]
                              : (byte - 128 - count) * 8;
}

static int any_file(struct client *c, uint8_t kind) {
  static const int sizes[] = {4096, 64, 0, 65536, 16384, 1, 4095, 1 << 20};
  int ends[2], fd = -1;
  switch (kind % 16) {
  case 8:
  case 9:
    MUST(pipe2(ends, O_CLOEXEC | O_NONBLOCK) == 0);
    close(ends[kind & 1]);
    return ends[!(kind & 1)];
  case 10:
    return open("/dev/null", O_RDWR | O_CLOEXEC);
  case 11:
    return open("/proc/self", O_RDONLY | O_CLOEXEC);
  case 12:
    return eventfd(0, EFD_CLOEXEC);
  case 13:
  case 14:
    return shim_dmabuf((size_t)sizes[kind / 16 % 8], kind & 1);
  case 15:
    return open("/dev/zero", O_RDONLY | O_CLOEXEC);
  }
  fd = memfd_create("fuzz", MFD_CLOEXEC | MFD_ALLOW_SEALING);
  MUST(fd >= 0 && ftruncate(fd, sizes[kind % 8]) == 0);
  if (c->memories < 8)
    c->memory[c->memories++] = fcntl(fd, F_DUPFD_CLOEXEC, 0);
  return fd;
}

static const char *text(uint8_t which) {
  static char most[1024];
  static const char *const texts[] = {"text/plain",  "",
                                      "UTF8_STRING", "text/plain;charset=utf-8",
                                      "%s%n",        "\xff\xfe"};
  if (which % 8 < 6)
    return texts[which % 8];
  memset(most, 'm', sizeof(most) - 1);
  most[which % 8 == 6 ? 255 : 1023] = '\0'; /* as long as is kept, or not */
  return most;
}

/* Sends it, and returns the number of what it made, if anything. The last
 * argument without a byte of its own gets 0. */
static uint32_t request(struct client *c, uint32_t id,
                        const struct wl_interface *interface, int opcode,
                        const uint8_t *args, int depth) {
  const struct wl_message *shape = &interface->methods[opcode];
  const struct object *target = object(c, id);
  struct message m = {.count = 2};
  uint32_t made = 0;
  int used = 0, at = 0;
  bool may_be_null = false;
  for (const char *s = shape->signature; *s; s++) {
    if (*s == '?') {
      may_be_null = true;
      continue;
    }
    if (*s >= '0' && *s <= '9') {
      if (target && target->interface == interface &&
          target->version < atoi(s) && args[7] < 0xf0)
        return 0; /* mostly not: that ends the client */
      continue;
    }
    const uint8_t byte = *s != 'n' && used < 8 ? args[used++] : 0;
    const struct wl_interface *type = shape->types[at++];
    switch (*s) {
    case 'i':
    case 'u':
      put(&m, (uint32_t)number(byte));
      break;
    case 'f':
      put(&m, byte < 0xc0 ? (uint32_t)number(byte & 0x7f) * 256
                          : (uint32_t)number(byte & 0x3f) * 37);
      break;
    case 's':
      if (may_be_null && byte >= 0xc0)
        put(&m, 0);
      else
        put_bytes(&m, text(byte), strlen(text(byte)) + 1);
      break;
    case 'a':
      put_bytes(&m, args, byte % 8);
      break;
    case 'h':
      put_fd(&m, any_file(c, byte));
      break;
    case 'o': {
      const uint32_t other = object_pick(c, type, byte, may_be_null, depth);
      put(&m, other);
      break;
    }
    case 'n':
      made = object_new(c, type, target ? target->version : 1);
      put(&m, made);
      break;
    }
    may_be_null = false;
  }
  if (!strcmp(shape->name, "attach") && object(c, m.words[2]))
    object(c, m.words[2])->attached = true;
  send_message(c, id, opcode, &m);
  /* Whatever ends an object is called one of these. */
  if (target && target->interface == interface &&
      (!strcmp(shape->name, "destroy") || !strcmp(shape->name, "release"))) {
    struct object *o = object(c, id);
    if (id >= THEIRS)
      *o = (struct object){0};
    else
      o->gone = true;
  }
  return made;
}

/* A request with these arguments, for the steps below. */
static uint32_t ask_with(struct client *c, uint32_t id, const char *name,
                         const uint32_t *words, size_t count,
                         const struct wl_interface *makes, int at, int fd) {
  const struct object *target = object(c, id);
  struct message m = {.count = 2};
  uint32_t made = 0;
  const struct wl_interface *interface = target ? target->interface : NULL;
  int opcode = 0;
  if (fd >= 0)
    put_fd(&m, fd);
  while (interface && opcode < interface->method_count &&
         strcmp(interface->methods[opcode].name, name) != 0)
    opcode++;
  if (!interface || opcode == interface->method_count) {
    send_bytes(c, NULL, 0, m.fds, m.fd_count); /* only closes it */
    return 0;
  }
  for (size_t i = 0; i < count; i++) {
    if (makes && (int)i == at)
      put(&m, made = object_new(c, makes, target->version));
    else
      put(&m, words[i]);
  }
  send_message(c, id, opcode, &m);
  return made;
}
#define ASK(c, id, name, makes, at, fd, ...)                                   \
  ask_with(c, id, name, (const uint32_t[]){__VA_ARGS__},                       \
           sizeof((const uint32_t[]){__VA_ARGS__}) / 4, makes, at, fd)

/* One without arguments. */
static void tell(struct client *c, uint32_t id, const char *name) {
  if (id)
    ask_with(c, id, name, NULL, 0, NULL, 0, -1);
}

static void done_with(struct client *c, uint32_t id) {
  tell(c, id, "destroy");
  if (id)
    object(c, id)->gone = true;
}

/* The one global of that kind. */
static uint32_t global(struct client *c, const struct wl_interface *interface) {
  return object_find(c, interface, 0, false);
}

/* A buffer that is right, but for what the bytes make wrong. */
static uint32_t buffer_make(struct client *c, const uint8_t *a) {
  static const int sizes[] = {0,  0, 0, 0,  -2, -1,  32, 64,
                              16, 8, 1, 33, 2,  100, 48, 17};
  const struct panel *panel = &world.panel;
  int width = sizes[a[1] % 16], height = sizes[a[1] / 16];
  width = width == 0    ? panel->width
          : width == -1 ? panel->width * 2
          : width == -2 ? panel->width / 2 + 1
                        : width;
  height = height == 0    ? panel->height
           : height == -1 ? panel->height * 2
           : height == -2 ? panel->height / 2 + 1
                          : height;
  if (a[3] & 0x80) { /* as sharp as the glass */
    width = width * panel->zoom / 100 + 1;
    height = height * panel->zoom / 100 + 1;
  }
  const int kind = a[0] % 8,
            more = a[3] % 8 == 7   ? 12
                   : a[3] % 8 == 6 ? 256
                                   : 0,
            stride = (width * 4 + 63) / 64 * 64 + more,
            offset = a[4] % 8 == 7   ? 64
                     : a[4] % 8 == 6 ? 4096
                                     : 0;
  const size_t size = (size_t)offset + (size_t)stride * (size_t)height;
  const bool opaque = a[2] & 1;
  if (kind == 7) {
    static const uint32_t colours[] = {0, 0xffffffff, 0x80000000, 0x01020304};
    return ASK(c, global(c, &wp_single_pixel_buffer_manager_v1_interface),
               "create_u32_rgba_buffer", &wl_buffer_interface, 0, -1, 0,
               colours[a[1] % 4], colours[a[1] / 4 % 4], colours[a[1] / 16 % 4],
               opaque ? 0xffffffff : colours[a[1] / 64]);
  }
  if (kind >= 4) { /* a dma-buf */
    const uint32_t dmabuf = global(c, &zwp_linux_dmabuf_v1_interface);
    const uint32_t params =
        ASK(c, dmabuf, "create_params", &zwp_linux_buffer_params_v1_interface,
            0, -1, 0);
    if (!params)
      return 0;
    const int fd = shim_dmabuf(size, a[5] & 1);
    struct stat st;
    fstat(fd, &st);
    if (a[5] & 2)
      shim_draws(fd);
    ASK(c, params, "add", NULL, 0, fd, 0, (uint32_t)offset, (uint32_t)stride, 0,
        0);
    uint32_t buffer = 0;
    if (a[5] & 4)
      ASK(c, params, "create", NULL, 0, -1, (uint32_t)width, (uint32_t)height,
          opaque ? 0x34325258 : 0x34325241, 0);
    else
      buffer = ASK(c, params, "create_immed", &wl_buffer_interface, 0, -1, 0,
                   (uint32_t)width, (uint32_t)height,
                   opaque ? 0x34325258 : 0x34325241, 0);
    if (buffer)
      object(c, buffer)->file = st.st_ino;
    done_with(c, params);
    return buffer;
  }
  const int fd = memfd_create("shm", MFD_CLOEXEC | MFD_ALLOW_SEALING);
  MUST(fd >= 0 && ftruncate(fd, (off_t)(kind == 3 ? size / 2 : size)) == 0);
  if (kind == 2)
    fcntl(fd, F_ADD_SEALS, F_SEAL_GROW);
  else if (c->memories < 8)
    c->memory[c->memories++] = fcntl(fd, F_DUPFD_CLOEXEC, 0);
  const uint32_t pool = ASK(c, global(c, &wl_shm_interface), "create_pool",
                            &wl_shm_pool_interface, 0, fd, 0, (uint32_t)size);
  if (!pool)
    return 0;
  const uint32_t buffer = ASK(c, pool, "create_buffer", &wl_buffer_interface, 0,
                              -1, 0, (uint32_t)offset, (uint32_t)width,
                              (uint32_t)height, (uint32_t)stride, opaque);
  if (!(a[5] & 1))
    done_with(c, pool);
  return buffer;
}

/* One more of a kind, with whatever it needs first. */
static uint32_t object_make(struct client *c,
                            const struct wl_interface *interface, int depth) {
  static const uint8_t none[10] = {0};
  if (depth > 5 || !interface)
    return 0;
  if (interface == &wl_buffer_interface)
    return buffer_make(c, none);
  /* These are for one surface each, which has nothing yet. */
  const bool fresh = interface == &xdg_surface_interface ||
                     interface == &xdg_toplevel_interface ||
                     interface == &xdg_popup_interface ||
                     interface == &wl_subsurface_interface ||
                     interface == &wp_viewport_interface ||
                     interface == &wp_fractional_scale_v1_interface ||
                     interface == &zwp_locked_pointer_v1_interface ||
                     interface == &zwp_confined_pointer_v1_interface;
  for (int i = 0; i < request_count; i++) {
    const struct wl_message *m =
        &requests[i].interface->methods[requests[i].opcode];
    const struct wl_interface *const *type = m->types;
    if (requests[i].interface == &wl_registry_interface)
      continue; /* the globals are there */
    for (const char *s = m->signature; *s; s++) {
      if (*s == '?' || (*s >= '0' && *s <= '9'))
        continue;
      if (*s != 'n' || *type++ != interface) {
        type += *s == 'n' ? 0 : 1;
        continue;
      }
      const struct wl_interface *from = requests[i].interface;
      const uint8_t args[10] = {fresh && from != &xdg_surface_interface ? 0xc0
                                                                        : 0};
      const uint32_t id = from == &xdg_surface_interface
                              ? object_make(c, from, depth + 1)
                              : object_pick(c, from, 0, false, depth + 1);
      const uint32_t made =
          id ? request(c, id, from, requests[i].opcode, args, depth + 1) : 0;
      if (made && interface == &xdg_positioner_interface) {
        ASK(c, made, "set_size", NULL, 0, -1, 20, 30);
        ASK(c, made, "set_anchor_rect", NULL, 0, -1, 1, 2, 9, 9);
      }
      return made;
    }
  }
  return 0;
}

/* What the server says */

static void heard(struct client *c, const uint32_t *words, size_t count) {
  struct object *o = object(c, words[0]);
  const uint32_t opcode = words[1] & 0xffff;
  if (!o || !o->interface || (int)opcode >= o->interface->event_count)
    return;
  if (o->interface == &wl_display_interface && opcode == 1 && count > 2 &&
      words[2] < OBJECTS)
    c->objects[0][words[2]] = (struct object){0};
  if (o->interface == &wl_registry_interface && opcode == 0)
    for (int i = 0; i < GLOBALS; i++)
      if (!strcmp((const char *)&words[4], globals[i]->name))
        c->names[i] = words[2];
  /* From here on the client may draw into it. */
  if (o->interface == &wl_buffer_interface && o->file && !o->attached)
    MUST(!world_reads(o->file));
  const struct wl_message *m = &o->interface->events[opcode];
  size_t at = 2;
  int arg = 0;
  for (const char *s = m->signature; *s && at < count; s++) {
    if (*s == '?' || (*s >= '0' && *s <= '9'))
      continue;
    if (*s == 'n' && object(c, words[at]))
      *object(c, words[at]) =
          (struct object){.interface = m->types[arg], .version = o->version};
    at += *s == 'h' ? 0 : *s == 's' || *s == 'a' ? 1 + (words[at] + 3) / 4 : 1;
    arg++;
  }
}

static void listen_to(struct client *c) {
  static uint32_t words[16384];
  if (c->fd < 0 || c->deaf)
    return;
  for (;;) {
    char control[CMSG_SPACE(28 * sizeof(int))];
    struct iovec iov = {words, sizeof(words)};
    struct msghdr message = {.msg_iov = &iov,
                             .msg_iovlen = 1,
                             .msg_control = control,
                             .msg_controllen = sizeof(control)};
    const ssize_t size =
        recvmsg(c->fd, &message, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (size <= 0) {
      if (size == 0 || errno != EAGAIN)
        hang_up(c);
      break;
    }
    for (struct cmsghdr *h = CMSG_FIRSTHDR(&message); h;
         h = CMSG_NXTHDR(&message, h))
      for (size_t i = 0; CMSG_LEN((i + 1) * sizeof(int)) <= h->cmsg_len; i++) {
        int fd;
        memcpy(&fd, CMSG_DATA(h) + i * sizeof(int), sizeof(fd));
        close(fd);
      }
    /* What a read cuts in two is lost: the names after it are too. */
    for (size_t at = 0; at + 2 <= (size_t)size / 4;) {
      const size_t length = words[at + 1] >> 18;
      if (length < 2 || at + length > (size_t)size / 4)
        break;
      heard(c, &words[at], length);
      at += length;
    }
  }
  for (int i = 0; i < OBJECTS; i++)
    c->objects[0][i].attached = false;
}

static void turn(void) {
  world_turn();
  for (int i = 0; i < CLIENTS; i++)
    listen_to(&clients[i]);
}

/* A client that has said hello, and has every global in its hands. */
static void arrive(struct client *c, uint8_t version) {
  int ends[2];
  if (c->fd >= 0 || c->lives >= 6 || world.stopped)
    return;
  MUST(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0,
                  ends) == 0);
  quiet = true;
  hang_up(c); /* files it made after it was ended */
  c->lives++;
  c->fd = ends[0];
  MUST(server_add_client(world.server, ends[1]));
  c->objects[0][1] =
      (struct object){.interface = &wl_display_interface, .version = 1};
  const uint32_t registry =
      ASK(c, 1, "get_registry", &wl_registry_interface, 0, -1, 0);
  turn();
  for (int i = 0; i < GLOBALS; i++) {
    struct message m = {.count = 2};
    if (!c->names[i])
      continue;
    const int most = globals[i] == &wl_compositor_interface             ? 5
                     : globals[i] == &wl_shm_interface                  ? 2
                     : globals[i] == &wl_seat_interface                 ? 7
                     : globals[i] == &xdg_wm_base_interface             ? 3
                     : globals[i] == &wl_output_interface               ? 4
                     : globals[i] == &wl_data_device_manager_interface  ? 3
                     : globals[i] == &zwp_linux_dmabuf_v1_interface     ? 4
                     : globals[i] == &zwp_pointer_gestures_v1_interface ? 3
                                                                        : 1;
    const int now = most > version % 8 ? most - version % 8 : 1;
    put(&m, c->names[i]);
    put_bytes(&m, globals[i]->name, strlen(globals[i]->name) + 1);
    put(&m, (uint32_t)now);
    put(&m, object_new(c, globals[i], now));
    send_message(c, registry, 0, &m);
  }
  turn();
  quiet = false;
}

/* Steps */

enum step {
  ANY_REQUEST, /* any, on anything */
  WINDOW,      /* a whole one, with a picture */
  DRAW,        /* a buffer into a surface, and a commit */
  SUBSURFACE,
  POPUP,
  CURSOR,
  ITS_SEAT, /* asks the seat for all it has, and the clipboard */
  BUFFER,
  SETTLE,
  LEAVES,
  CUTS, /* the memory it shares */
  DEAF,
  BYTES,
  LATER,
  REFRESH,
  RELEASE,
  GPU_DONE,
  FINGER,
  FINGERS, /* on a real touchpad */
  PEN_STEP,
  MICE,
  KEY_STEP,
  PLUG,
  ZYGONE, /* what zygone asks the screen process for */
  LINE,   /* into the control pipe */
  NO_MEMORY,
  STEPS
};

static uint32_t draw(struct client *c, uint32_t surface, const uint8_t *a) {
  uint32_t buffer = a[7] & 1
                        ? object_find(c, &wl_buffer_interface, a[7] / 2, false)
                        : buffer_make(c, a);
  if (a[7] == 0xfe)
    buffer = 0;
  if (!surface)
    return 0;
  ASK(c, surface, "attach", NULL, 0, -1, buffer, 0, 0);
  if (object(c, buffer))
    object(c, buffer)->attached = true;
  if (a[6] & 1)
    ASK(c, surface, "damage", NULL, 0, -1, 0, 0, INT32_MAX, INT32_MAX);
  if (a[6] & 2 && object(c, surface)->version >= 4)
    ASK(c, surface, "damage_buffer", NULL, 0, -1, a[6], a[7], 9, 300);
  if (a[6] & 4)
    ASK(c, surface, "frame", &wl_callback_interface, 0, -1, 0);
  if (a[6] & 8)
    ASK(c, global(c, &wp_presentation_interface), "feedback",
        &wp_presentation_feedback_interface, 1, -1, surface, 0);
  if (a[6] & 16 && object(c, surface)->version >= 3)
    ASK(c, surface, "set_buffer_scale", NULL, 0, -1, 1 + (a[6] >> 5));
  if (!(a[7] & 0x80))
    tell(c, surface, "commit");
  return buffer;
}

static uint32_t surface_make(struct client *c) {
  return ASK(c, global(c, &wl_compositor_interface), "create_surface",
             &wl_surface_interface, 0, -1, 0);
}

static uint32_t xdg_make(struct client *c, uint32_t surface) {
  return ASK(c, global(c, &xdg_wm_base_interface), "get_xdg_surface",
             &xdg_surface_interface, 0, -1, 0, surface);
}

static int far(uint8_t byte) {
  return byte < 0xf0 ? (byte - 0x70) * 2 : number(byte - 0xf0 + 128);
}

static void inputs(struct client *c) {
  const uint32_t seat = global(c, &wl_seat_interface),
                 manager = global(c, &wl_data_device_manager_interface),
                 gestures = global(c, &zwp_pointer_gestures_v1_interface);
  if (!seat)
    return;
  const int version = object(c, seat)->version;
  if (version >= 1 && world.server->capabilities & WL_SEAT_CAPABILITY_POINTER) {
    const uint32_t pointer =
        ASK(c, seat, "get_pointer", &wl_pointer_interface, 0, -1, 0);
    if (gestures) {
      ASK(c, gestures, "get_swipe_gesture",
          &zwp_pointer_gesture_swipe_v1_interface, 0, -1, 0, pointer);
      ASK(c, gestures, "get_pinch_gesture",
          &zwp_pointer_gesture_pinch_v1_interface, 0, -1, 0, pointer);
      if (object(c, gestures)->version >= 3)
        ASK(c, gestures, "get_hold_gesture",
            &zwp_pointer_gesture_hold_v1_interface, 0, -1, 0, pointer);
    }
  }
  ASK(c, seat, "get_keyboard", &wl_keyboard_interface, 0, -1, 0);
  ASK(c, seat, "get_touch", &wl_touch_interface, 0, -1, 0);
  if (manager)
    ASK(c, manager, "get_data_device", &wl_data_device_interface, 0, -1, 0,
        seat);
}

/* A packet of a touchscreen's or a touchpad's: one finger, or as many as
 * a[3] says side by side. */
static void touch(int fd, const uint8_t *a, int most_x, int most_y) {
  int events[32][3], n = 0;
  const int count = 1 + (a[3] & 3);
  for (int i = 0; i < count; i++) {
    events[n][0] = EV_ABS, events[n][1] = ABS_MT_SLOT;
    events[n++][2] = (a[0] + i) % 18;
    if (a[1] & 3) {
      events[n][0] = EV_ABS, events[n][1] = ABS_MT_TRACKING_ID;
      events[n++][2] = a[1] & 2 ? -1 : a[2] + i;
    }
    if (a[1] & 4) {
      events[n][0] = EV_ABS, events[n][1] = ABS_MT_PRESSURE;
      events[n++][2] = a[1] >> 6;
    }
    if (!(a[1] & 8)) {
      events[n][0] = EV_ABS, events[n][1] = ABS_MT_POSITION_X;
      events[n++][2] = a[4] * most_x / 255 + i * (a[6] % 64);
      events[n][0] = EV_ABS, events[n][1] = ABS_MT_POSITION_Y;
      events[n++][2] = a[5] * most_y / 255 + i * (a[6] / 64 * 40);
    }
  }
  if (a[1] & 16) {
    events[n][0] = EV_KEY, events[n][1] = BTN_LEFT + a[7] % 3;
    events[n++][2] = a[1] >> 5 & 1;
  }
  events[n][0] = EV_SYN, events[n][1] = a[8] == 0xff ? SYN_DROPPED : 0;
  events[n++][2] = 0;
  world_events(fd, (const int(*)[3])events, n);
}

static void step(const uint8_t *s, const uint8_t *shape) {
  const uint8_t *a = s + 2;
  struct client *c = &clients[(s[1] & 7) % (1 + shape[7] % CLIENTS)];
  const int what = s[0] < 0x60 ? ANY_REQUEST : (s[0] - 0x60) % STEPS;
  if (what < LATER && c->fd < 0)
    arrive(c, shape[6] < 0xc0 ? 0 : a[9]);
  switch (what) {
  case ANY_REQUEST: {
    const int which = a[0] % request_count;
    const struct wl_interface *interface = requests[which].interface;
    const uint32_t id = object_pick(c, interface, a[1], false, 0);
    if (id && interface == &wl_registry_interface) {
      const int i = a[2] % GLOBALS, j = a[3] < 0xf0 ? i : a[3] % GLOBALS;
      struct message m = {.count = 2};
      put(&m, a[5] < 0xf0 ? c->names[i] : a[5]);
      put_bytes(&m, globals[j]->name, strlen(globals[j]->name) + 1);
      put(&m, 1 + a[4] % 8);
      put(&m, object_new(c, globals[j], 1 + a[4] % 8));
      send_message(c, id, 0, &m);
    } else if (id) {
      request(c, id, interface, requests[which].opcode, a + 2, 0);
    }
    break;
  }
  case WINDOW: {
    const uint32_t surface = surface_make(c), xdg = xdg_make(c, surface);
    ASK(c, xdg, "get_toplevel", &xdg_toplevel_interface, 0, -1, 0);
    if (a[9] & 1)
      ASK(c, xdg, "set_window_geometry", NULL, 0, -1, (uint32_t)far(a[8]),
          (uint32_t)far(a[9]), 50, 60);
    if (a[9] & 2)
      ASK(c, global(c, &wp_fractional_scale_manager_v1_interface),
          "get_fractional_scale", &wp_fractional_scale_v1_interface, 0, -1, 0,
          surface);
    tell(c, surface, "commit");
    draw(c, surface, a);
    break;
  }
  case DRAW:
    draw(c, object_pick(c, &wl_surface_interface, a[8], false, 0), a);
    break;
  case SUBSURFACE: {
    const uint32_t parent =
                       object_pick(c, &wl_surface_interface, a[8], false, 0),
                   surface = surface_make(c),
                   sub = ASK(c, global(c, &wl_subcompositor_interface),
                             "get_subsurface", &wl_subsurface_interface, 0, -1,
                             0, surface, parent);
    ASK(c, sub, "set_position", NULL, 0, -1, (uint32_t)far(a[9]),
        (uint32_t)far(a[8] * 7 & 0xff));
    if (a[4] & 0x80)
      tell(c, sub, "set_desync");
    draw(c, surface, a);
    tell(c, parent, "commit");
    break;
  }
  case POPUP: {
    const uint32_t positioner = object_make(c, &xdg_positioner_interface, 0);
    const uint32_t parent =
        object_pick(c, &xdg_surface_interface, a[8], true, 0);
    const uint32_t surface = surface_make(c), xdg = xdg_make(c, surface);
    ASK(c, positioner, "set_anchor", NULL, 0, -1, a[9] % 10);
    ASK(c, positioner, "set_gravity", NULL, 0, -1, a[9] / 16);
    ASK(c, positioner, "set_offset", NULL, 0, -1, (uint32_t)far(a[9]),
        (uint32_t)far(a[8]));
    const uint32_t popup = ASK(c, xdg, "get_popup", &xdg_popup_interface, 0, -1,
                               0, parent, positioner);
    if (a[4] & 0x80)
      ASK(c, popup, "grab", NULL, 0, -1, global(c, &wl_seat_interface), 0);
    tell(c, surface, "commit");
    draw(c, surface, a);
    break;
  }
  case CURSOR: {
    const uint32_t surface = surface_make(c);
    const uint32_t pointer =
        object_pick(c, &wl_pointer_interface, a[8] & 0x7f, true, 0);
    ASK(c, pointer, "set_cursor", NULL, 0, -1, 0, surface, (uint32_t)far(a[9]),
        3);
    draw(c, surface, a);
    break;
  }
  case ITS_SEAT:
    inputs(c);
    break;
  case BUFFER:
    buffer_make(c, a);
    break;
  case SETTLE:
    tell(c, object_pick(c, &wl_surface_interface, a[0], false, 0), "commit");
    break;
  case LEAVES:
    if (a[0] < 0x60)
      hang_up(c);
    break;
  case CUTS:
    if (c->memories)
      (void)!ftruncate(c->memory[a[0] % c->memories], number(a[1]) & 0xffff);
    break;
  case DEAF: {
    const int least = 1;
    c->deaf = a[0] & 1;
    if (c->fd >= 0 && c->deaf)
      setsockopt(c->fd, SOL_SOCKET, SO_RCVBUF, &least, sizeof(least));
    break;
  }
  case BYTES: {
    const int fd = a[9] & 1 ? any_file(c, a[9] >> 1) : -1;
    send_bytes(c, a, a[8] % 10, &fd, fd >= 0);
    break;
  }
  case LATER: {
    static const int ms[] = {1,   5,   8,   11,  16,  41,   60,   101,
                             150, 181, 200, 301, 501, 1000, 2001, 4001};
    shim_later(ms[a[0] % 16]);
    break;
  }
  case REFRESH:
    world_vsync();
    break;
  case RELEASE:
    world_release();
    break;
  case GPU_DONE:
    shim_signal(a[0]);
    break;
  case FINGER:
    touch(world.touch, a, 1079, 2339);
    break;
  case FINGERS:
    touch(world.devices[DEVICE_PAD], a, 2000, 1500);
    break;
  case PEN_STEP: {
    const int events[][3] = {
        {EV_ABS, ABS_X, a[4] * 32},
        {EV_ABS, ABS_Y, a[5] * 32},
        {EV_KEY, BTN_TOOL_PEN + (a[3] & 1), a[0] & 1},
        {EV_KEY, BTN_TOUCH, a[0] >> 1 & 1},
        {EV_KEY, a[3] & 2 ? BTN_STYLUS : BTN_STYLUS2, a[0] >> 2 & 1},
        {EV_SYN, a[8] == 0xff ? SYN_DROPPED : 0, 0}};
    world_events(world.devices[DEVICE_PEN], events, 6);
    break;
  }
  case MICE: {
    const int events[][3] = {
        {EV_REL, REL_X, (int8_t)a[4]},
        {EV_REL, REL_Y, (int8_t)a[5]},
        {EV_REL, a[3] & 1 ? REL_WHEEL : REL_HWHEEL, (int8_t)a[6] / 32},
        {EV_KEY, BTN_MOUSE + a[7] % 20, a[0] & 1},
        {EV_SYN, a[8] == 0xff ? SYN_DROPPED : 0, 0}};
    const int from = a[3] >> 1 & 1;
    world_events(world.devices[DEVICE_MICE], &events[from], 5 - from);
    break;
  }
  case KEY_STEP: {
    const int events[][3] = {{EV_KEY, a[1] * 3, a[0] % 3}, {EV_SYN, 0, 0}};
    world_events(world.devices[DEVICE_KEYS], events, 2);
    break;
  }
  case PLUG:
    world_device(a[0] % 4, a + 1);
    break;
  case ZYGONE: {
    static const uint8_t asks[] = {
        CONTROL_SHOW,      CONTROL_SHOW,   CONTROL_SLEEP,    CONTROL_WAKE,
        CONTROL_HIDE,      CONTROL_MOUSE,  CONTROL_TOUCHPAD, CONTROL_TURN,
        CONTROL_ZOOM,      CONTROL_BUTTON, CONTROL_VOLUME,   CONTROL_CUTOUT,
        CONTROL_ZOOM,      CONTROL_TURN,   CONTROL_TOUCHPAD, CONTROL_GPU,
        CONTROL_BRIGHTNESS};
    const int ask = asks[a[0] % sizeof(asks)];
    world_ask(ask, ask == CONTROL_TURN     ? a[1] % 4 * 90
                   : ask == CONTROL_ZOOM   ? 50 + a[1]
                   : ask == CONTROL_BUTTON ? a[1] * 8
                                           : a[1]);
    break;
  }
  case NO_MEMORY:
    shim_no_memory = 1 + a[0] % 16;
    break;
  case LINE: {
    static const char *const lines[] = {
        "touchpad on\n", "rotate 90\n", "scale 150\n", "mouse 1000\n",
        "cutout on\n",   "scale 50\n",  "rotate 0\n",  "touchpad off\n"};
    (void)!write(world.control, lines[a[0] % 8], strlen(lines[a[0] % 8]));
    break;
  }
  }
  if (!(s[1] & 0x80))
    turn();
}

/* What the server puts off to when it is idle is lost when it ends, and so is
 * the process. */
const char *__lsan_default_suppressions(void);
const char *__lsan_default_suppressions(void) {
  return "leak:wl_event_loop_add_idle\n";
}

int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerInitialize(int *argc, char ***argv) {
  (void)argc;
  (void)argv;
  signal(SIGPIPE, SIG_IGN); /* a device the server had no memory for */
  const struct wl_interface *found[64] = {&wl_display_interface};
  int count = 1;
  for (int i = 0; i < GLOBALS; i++)
    found[count++] = globals[i];
  for (int i = 0; i < count; i++) {
    for (int j = 0; j < found[i]->method_count + found[i]->event_count; j++) {
      const struct wl_message *m =
          j < found[i]->method_count
              ? &found[i]->methods[j]
              : &found[i]->events[j - found[i]->method_count];
      int at = 0;
      for (const char *s = m->signature; *s; s++) {
        if (*s == '?' || (*s >= '0' && *s <= '9'))
          continue;
        const struct wl_interface *type = m->types[at++];
        bool known = !type;
        for (int k = 0; k < count; k++)
          known |= found[k] == type;
        if (!known)
          found[count++] = type;
      }
      if (j < found[i]->method_count) {
        requests[request_count].interface = found[i];
        requests[request_count++].opcode = j;
      }
    }
  }
  MUST(count < 64 && request_count < 256);
  if (getenv("FUZZ_LIST")) { /* for seeds.py */
    for (int i = 0; i < request_count; i++)
      printf("%s.%s\n", requests[i].interface->name,
             requests[i].interface->methods[requests[i].opcode].name);
    exit(0);
  }
  return 0;
}

static void begin(const uint8_t *shape) {
  for (int i = 0; i < CLIENTS; i++) {
    clients[i].fd = -1;
    clients[i].lives = 0;
  }
  world_begin(shape);
}

static void end(void) {
  for (int i = 0; i < CLIENTS; i++)
    hang_up(&clients[i]);
  world_end();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
#if STEP_BYTES == 12
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < WORLD_BYTES)
    return -1;
  begin(data);
  if (getenv("FUZZ_WIRE") && (wire = fopen(getenv("FUZZ_WIRE"), "wb")))
    fwrite(data, 1, WORLD_BYTES, wire);
  for (size_t at = WORLD_BYTES; at + STEP_BYTES <= size && !world.stopped;
       at += STEP_BYTES)
    step(&data[at], data);
  if (wire)
    fclose(wire);
  wire = NULL;
  end();
  return 0;
}
#endif
