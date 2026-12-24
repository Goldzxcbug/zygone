/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Pictures that the guest drew with its GPU. Not every phone's gralloc or GPU
 * driver takes them (layer.c tries), and then the CPU reads them like any other
 * memory. That needs rows of plain pixels, and linear is all that a guest is
 * offered. */
#include "internal.h"

#include <errno.h>
#include <fcntl.h>
#include <linux-dmabuf-server-protocol.h>
#include <linux/dma-buf.h>
#include <linux/magic.h>
#include <linux/memfd.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/vfs.h>
#include <unistd.h>

#define FORMAT_XRGB8888 0x34325258 /* as drm_fourcc.h has them */
#define FORMAT_ARGB8888 0x34325241
#define MAX_SIZE 16384

/* The layout is the protocol's. Modifier 0 is linear. */
static const struct {
  uint32_t format, pad;
  uint64_t modifier;
} table[] = {{FORMAT_XRGB8888, 0, 0}, {FORMAT_ARGB8888, 0, 0}};
#define FORMATS (sizeof(table) / sizeof(table[0]))

struct params {
  int fd; /* -1 until a plane is added */
  uint32_t offset, stride;
  uint64_t modifier;
  bool used;
  struct server *server;
};

static void destroy_resource(struct wl_client *client,
                             struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

/* Buffers */

void dmabuf_unref(struct dmabuf *dmabuf) {
  if (!dmabuf || --dmabuf->refs > 0)
    return;
  if (dmabuf->picture)
    dmabuf->panel->forget(dmabuf->panel, dmabuf->picture);
  if (dmabuf->drawing)
    wl_event_source_remove(dmabuf->drawing);
  munmap(dmabuf->map, dmabuf->size);
  close(dmabuf->fd);
  free(dmabuf);
}

/* Waits for the writers that the kernel knows of, and drops what the CPU's
 * cache still has of an older picture.
 * shortcut: the kernel wants DMA_BUF_SYNC_END after a read too, which passes
 * over the cache once more. Without it an old kernel's ION keeps the buffer
 * mapped for itself until it is freed. Add it if a phone runs out of that. */
void dmabuf_sync(const struct dmabuf *dmabuf) {
  const struct dma_buf_sync sync = {DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
  while (ioctl(dmabuf->fd, DMA_BUF_IOCTL_SYNC, &sync) < 0 &&
         (errno == EINTR || errno == EAGAIN))
    ;
}

static const struct wl_buffer_interface buffer_impl = {.destroy =
                                                           destroy_resource};

static void buffer_gone(struct wl_resource *resource) {
  dmabuf_unref(wl_resource_get_user_data(resource));
}

struct dmabuf *dmabuf_get(struct wl_resource *buffer) {
  return wl_resource_instance_of(buffer, &wl_buffer_interface, &buffer_impl)
             ? wl_resource_get_user_data(buffer)
             : NULL;
}

/* A file could be cut short while we read it, and that would end us. A dma-buf
 * cannot. They have a file system of their own since Linux 5.3. Before that
 * they were the anonymous files that answer to the sync: those cannot be cut.
 * Not by their mode: the Galaxy S10's 4.14 says they are character devices. */
static bool is_dmabuf(int fd) {
  const struct dma_buf_sync sync = {DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ};
  struct statfs fs;
  if (fstatfs(fd, &fs) != 0)
    return false;
  return fs.f_type == DMA_BUF_MAGIC ||
         (fs.f_type == ANON_INODE_FS_MAGIC &&
          ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync) == 0);
}

/* Takes the fd when it works out. */
static struct dmabuf *import(struct params *params, int width, int height,
                             uint32_t format) {
  if (!is_dmabuf(params->fd))
    return NULL;
  const off_t end = lseek(params->fd, 0, SEEK_END);
  struct dmabuf *dmabuf = calloc(1, sizeof(*dmabuf));
  void *map =
      dmabuf && end > 0 && end <= INT32_MAX
          ? mmap(NULL, (size_t)end, PROT_READ, MAP_SHARED, params->fd, 0)
          : MAP_FAILED;
  if (map == MAP_FAILED) {
    free(dmabuf);
    return NULL;
  }
  *dmabuf = (struct dmabuf){.refs = 1,
                            .fd = params->fd,
                            .map = map,
                            .size = (size_t)end,
                            .pixels = (const uint8_t *)map + params->offset,
                            .width = width,
                            .height = height,
                            .stride = (int)params->stride,
                            .opaque = format == FORMAT_XRGB8888};
  params->fd = -1;
  return dmabuf;
}

/* zwp_linux_buffer_params_v1 */

static void params_add(struct wl_client *client, struct wl_resource *resource,
                       int fd, uint32_t plane, uint32_t offset, uint32_t stride,
                       uint32_t modifier_hi, uint32_t modifier_lo) {
  (void)client;
  struct params *params = wl_resource_get_user_data(resource);
  if (params->used || plane != 0 || params->fd >= 0) {
    close(fd);
    wl_resource_post_error(
        resource,
        params->used ? ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED
        : plane != 0 ? ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_IDX
                     : ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_PLANE_SET,
        "these formats have one plane, once");
    return;
  }
  params->fd = fd;
  params->offset = offset;
  params->stride = stride;
  params->modifier = (uint64_t)modifier_hi << 32 | modifier_lo;
}

/* id is 0 when the client wants to hear how it went. */
static void create(struct wl_client *client, struct wl_resource *resource,
                   uint32_t id, int width, int height, uint32_t format,
                   uint32_t flags) {
  struct params *params = wl_resource_get_user_data(resource);
  if (params->used) {
    wl_resource_post_error(
        resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_ALREADY_USED, "used before");
    return;
  }
  params->used = true;
  if (params->fd < 0) {
    wl_resource_post_error(
        resource, ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INCOMPLETE, "no plane");
    return;
  }
  if ((format != FORMAT_XRGB8888 && format != FORMAT_ARGB8888) ||
      params->modifier != 0) {
    wl_resource_post_error(resource,
                           ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_FORMAT,
                           "format %08x was not offered", format);
    return;
  }
  if (width < 1 || height < 1 || width > MAX_SIZE || height > MAX_SIZE) {
    wl_resource_post_error(resource,
                           ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_DIMENSIONS,
                           "size %dx%d", width, height);
    return;
  }
  const off_t end = lseek(params->fd, 0, SEEK_END);
  const uint64_t needed = params->offset +
                          (uint64_t)params->stride * (uint64_t)(height - 1) +
                          (uint64_t)width * 4;
  if (params->stride < (uint32_t)width * 4 || params->stride % 4 ||
      params->offset % 4 || (end >= 0 && needed > (uint64_t)end)) {
    wl_resource_post_error(resource,
                           ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_OUT_OF_BOUNDS,
                           "%dx%d does not fit", width, height);
    return;
  }

  struct dmabuf *dmabuf =
      flags || end < 0 ? NULL : import(params, width, height, format);
  struct wl_resource *buffer =
      dmabuf ? wl_resource_create(client, &wl_buffer_interface, 1, id) : NULL;
  if (buffer) {
    wl_resource_set_implementation(buffer, &buffer_impl, dmabuf, buffer_gone);
    kgsl_meet(params->server, client);
    if (id == 0)
      zwp_linux_buffer_params_v1_send_created(resource, buffer);
    return;
  }
  dmabuf_unref(dmabuf);
  if (id == 0)
    zwp_linux_buffer_params_v1_send_failed(resource);
  else
    wl_resource_post_error(resource,
                           ZWP_LINUX_BUFFER_PARAMS_V1_ERROR_INVALID_WL_BUFFER,
                           "cannot read this buffer");
}

static void params_create(struct wl_client *client,
                          struct wl_resource *resource, int width, int height,
                          uint32_t format, uint32_t flags) {
  create(client, resource, 0, width, height, format, flags);
}

static void params_create_immed(struct wl_client *client,
                                struct wl_resource *resource, uint32_t id,
                                int width, int height, uint32_t format,
                                uint32_t flags) {
  create(client, resource, id, width, height, format, flags);
}

static const struct zwp_linux_buffer_params_v1_interface params_impl = {
    .destroy = destroy_resource,
    .add = params_add,
    .create = params_create,
    .create_immed = params_create_immed};

static void params_gone(struct wl_resource *resource) {
  struct params *params = wl_resource_get_user_data(resource);
  if (params->fd >= 0)
    close(params->fd);
  free(params);
}

/* zwp_linux_dmabuf_v1 */

static void create_params(struct wl_client *client,
                          struct wl_resource *resource, uint32_t id) {
  struct params *params = calloc(1, sizeof(*params));
  struct wl_resource *created =
      params ? wl_resource_create(client, &zwp_linux_buffer_params_v1_interface,
                                  wl_resource_get_version(resource), id)
             : NULL;
  if (!created) {
    free(params);
    wl_resource_post_no_memory(resource);
    return;
  }
  params->fd = -1;
  params->server = wl_resource_get_user_data(resource);
  wl_resource_set_implementation(created, &params_impl, params, params_gone);
}

static const struct zwp_linux_dmabuf_feedback_v1_interface feedback_impl = {
    .destroy = destroy_resource};

/* Which GPU to draw with, and what to draw into. It never changes. */
static void default_feedback(struct wl_client *client,
                             struct wl_resource *resource, uint32_t id) {
  const struct server *server = wl_resource_get_user_data(resource);
  struct wl_resource *feedback =
      wl_resource_create(client, &zwp_linux_dmabuf_feedback_v1_interface,
                         wl_resource_get_version(resource), id);
  if (!feedback) {
    wl_resource_post_no_memory(resource);
    return;
  }
  wl_resource_set_implementation(feedback, &feedback_impl, NULL, NULL);
  uint64_t gpu = server->panel->gpu;
  uint16_t all[FORMATS];
  for (size_t i = 0; i < FORMATS; i++)
    all[i] = (uint16_t)i;
  struct wl_array device = {.size = sizeof(gpu), .data = &gpu},
                  formats = {.size = sizeof(all), .data = all};
  zwp_linux_dmabuf_feedback_v1_send_format_table(feedback, server->format_table,
                                                 sizeof(table));
  zwp_linux_dmabuf_feedback_v1_send_main_device(feedback, &device);
  zwp_linux_dmabuf_feedback_v1_send_tranche_target_device(feedback, &device);
  zwp_linux_dmabuf_feedback_v1_send_tranche_flags(feedback, 0);
  zwp_linux_dmabuf_feedback_v1_send_tranche_formats(feedback, &formats);
  zwp_linux_dmabuf_feedback_v1_send_tranche_done(feedback);
  zwp_linux_dmabuf_feedback_v1_send_done(feedback);
}

static void surface_feedback(struct wl_client *client,
                             struct wl_resource *resource, uint32_t id,
                             struct wl_resource *surface) {
  (void)surface;
  default_feedback(client, resource, id);
}

static const struct zwp_linux_dmabuf_v1_interface dmabuf_impl = {
    .destroy = destroy_resource,
    .create_params = create_params,
    .get_default_feedback = default_feedback,
    .get_surface_feedback = surface_feedback};

static void dmabuf_bind(struct wl_client *client, void *data, uint32_t version,
                        uint32_t id) {
  struct wl_resource *resource = wl_resource_create(
      client, &zwp_linux_dmabuf_v1_interface, (int)version, id);
  if (!resource) {
    wl_client_post_no_memory(client);
    return;
  }
  wl_resource_set_implementation(resource, &dmabuf_impl, data, NULL);
  if (version >= ZWP_LINUX_DMABUF_V1_GET_DEFAULT_FEEDBACK_SINCE_VERSION)
    return; /* it asks for the feedback */
  for (size_t i = 0; i < FORMATS; i++) {
    if (version >= ZWP_LINUX_DMABUF_V1_MODIFIER_SINCE_VERSION)
      zwp_linux_dmabuf_v1_send_modifier(resource, table[i].format, 0, 0);
    else
      zwp_linux_dmabuf_v1_send_format(resource, table[i].format);
  }
}

void dmabuf_init(struct server *server) {
  server->format_table = -1;
  if (!server->panel->gpu)
    return;
  /* A syscall, because the libc of Android 10 has no memfd_create(). */
  const int fd = (int)syscall(__NR_memfd_create, "formats",
                              MFD_CLOEXEC | MFD_ALLOW_SEALING);
  /* Every client gets this file, so none of them may change it. */
  if (fd < 0 || write(fd, table, sizeof(table)) != sizeof(table) ||
      fcntl(fd, F_ADD_SEALS,
            F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) < 0) {
    if (fd >= 0)
      close(fd);
    return; /* the guest draws with its CPU then */
  }
  server->format_table = fd;
  wl_global_create(server->display, &zwp_linux_dmabuf_v1_interface, 4, server,
                   dmabuf_bind);
}

void dmabuf_finish(struct server *server) {
  if (server->format_table >= 0)
    close(server->format_table);
}
