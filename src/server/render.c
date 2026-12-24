/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "internal.h"

#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

#define CHUNK 256 /* pixels read from a client's memory at once */
/* shortcut: of what a guest stacks, no more than this many times the area is
 * drawn, and the bottom is left out. One takes up to 26 ms on the A16, and
 * nobody else is served meanwhile. Raise it if a desktop ever gets there. */
#define MAX_STACK 32

static inline uint32_t to_rgba(uint32_t argb) {
  return (argb & 0xff00ff00u) | (argb & 0xff) << 16 | (argb >> 16 & 0xff);
}

/* Both premultiplied. Two channels at a time, rounded. */
static inline uint32_t over(uint32_t src, uint32_t dst) {
  const uint32_t keep = 255 - (src >> 24);
  uint32_t rb = (dst & 0xff00ff) * keep + 0x800080,
           ga = (dst >> 8 & 0xff00ff) * keep + 0x800080;
  rb = (rb + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
  ga = (ga + (ga >> 8 & 0xff00ff)) & 0xff00ff00u;
  return src + (rb | ga);
}

static void copy_row(const uint32_t *from, uint32_t *to, int count) {
  int i = 0;
#ifdef __ARM_NEON
  for (; i + 16 <= count; i += 16) {
    uint8x16x4_t pixels = vld4q_u8((const uint8_t *)(from + i));
    const uint8x16_t blue = pixels.val[0];
    pixels.val[0] = pixels.val[2];
    pixels.val[2] = blue;
    pixels.val[3] = vdupq_n_u8(255);
    vst4q_u8((uint8_t *)(to + i), pixels);
  }
#endif
  for (; i < count; i++)
    to[i] = to_rgba(from[i]) | 0xff000000u;
}

static bool signalled(int fence, int64_t until) {
  struct pollfd done = {.fd = fence, .events = POLLIN};
  const int64_t left = until - now_ms();
  return poll(&done, 1, left > 0 ? (int)left : 0) != 0;
}

/* Waits for the client's GPU, but not past until: one that hangs, or a fence
 * that the client made itself, would hold the server for good. The picture is
 * then read as it is, and once more when it is drawn after all. */
static void wait_drawn(struct buffer *buffer, struct server *server,
                       int64_t until) {
  if (buffer->late)
    until = 0;
  if (buffer->fence >= 0 && signalled(buffer->fence, until)) {
    close(buffer->fence);
    buffer->fence = -1;
  }
  if (buffer->fence < 0 && signalled(buffer->dmabuf->fd, until)) {
    dmabuf_sync(buffer->dmabuf); /* it waits too, and with no limit */
    buffer->synced = true;
    return;
  }
  static bool said;
  if (!said)
    server_log("a guest's GPU does not finish a picture: it is copied as it "
               "is, and again when it is done");
  buffer->late = said = true;
  /* Adreno's dma-buf has no fence, and would say that it is drawn. */
  direct_drawn(server, buffer->dmabuf,
               buffer->fence >= 0 ? buffer->fence : buffer->dmabuf->fd);
}

/* opaque: its alpha can be left out, as it is in XRGB8888 or over black. clip
 * is in the pixels drawn, density percent of the panel's. until: for
 * wait_drawn(). */
static void draw_surface(const struct placed *placed, bool opaque,
                         uint32_t *pixels, int stride, struct rect clip,
                         int density, int64_t until) {
  const struct surface *surface = placed->surface;
  struct buffer *buffer = surface->current.buffer;
  /* Pixels of the buffer, for this many of the panel */
  const int64_t from_scale = surface->current.scale, to_scale = placed->scale;
  const struct rect at = {
      panel_pixels(placed->x, density), panel_pixels(placed->y, density),
      panel_pixels(placed->x + to_panel(surface_width(surface), placed->scale),
                   density),
      panel_pixels(placed->y + to_panel(surface_height(surface), placed->scale),
                   density)};
  const int width = at.x2 - at.x1, height = at.y2 - at.y1;
  const struct rect area = rect_intersect(clip, at);
  if (rect_empty(area))
    return;
  /* With a viewport: the part of the buffer it names, stretched over the
   * surface's place, in 256ths of the buffer's pixels. viewport_check() kept it
   * inside the buffer. */
  const struct view *view = &surface->current.view;
  const bool part = view->width > 0;
  const int64_t part_x = part ? view->x * from_scale : 0,
                part_y = part ? view->y * from_scale : 0,
                part_w = part ? view->width * from_scale
                              : (int64_t)buffer->width * 256,
                part_h = part ? view->height * from_scale
                              : (int64_t)buffer->height * 256;
  /* One of the buffer's pixels for each one drawn. */
  const bool viewed = surface_viewed(surface) || density != 100;
  const bool same = viewed ? part_x % 256 == 0 && part_y % 256 == 0 &&
                                 part_w == (int64_t)width * 256 &&
                                 part_h == (int64_t)height * 256
                           : from_scale == to_scale;
  const int64_t first = viewed ? part_x / 256 : 0;

  const uint8_t *source;
  int source_stride;
  if (buffer->shm) {
    /* A client can shrink its memory under us. libwayland then gives us zeros
     * and ends the client. */
    wl_shm_buffer_begin_access(buffer->shm);
    source = wl_shm_buffer_get_data(buffer->shm);
    source_stride = wl_shm_buffer_get_stride(buffer->shm);
  } else if (buffer->dmabuf) {
    if (!buffer->synced)
      wait_drawn(buffer, surface->server, until);
    source = buffer->dmabuf->pixels;
    source_stride = buffer->dmabuf->stride;
  } else {
    source = (const uint8_t *)&buffer->pixel;
    source_stride = 4;
  }
  for (int y = area.y1; y < area.y2; y++) {
    const int64_t row = viewed ? (part_y + (y - at.y1) * part_h / height) / 256
                               : (y - at.y1) * from_scale / to_scale;
    const uint32_t *from =
        (const uint32_t *)(source + (size_t)row * (size_t)source_stride);
    uint32_t *to = pixels + (size_t)y * (size_t)stride + area.x1;
    const int count = area.x2 - area.x1;
    if (opaque && same) {
      copy_row(from + first + (area.x1 - at.x1), to, count);
    } else if (same) {
      /* A GPU's memory may be uncached: read a pixel at a time, KWin's
       * full-screen layer took 130 ms to blend on the A16, a chunk at a time
       * 26. */
      for (int i = 0; i < count; i += CHUNK) {
        uint32_t chunk[CHUNK];
        const int n = count - i < CHUNK ? count - i : CHUNK;
        memcpy(chunk, from + first + (area.x1 - at.x1) + i, (size_t)n * 4);
        for (int j = 0; j < n; j++) {
          const uint32_t p = to_rgba(chunk[j]);
          to[i + j] = p >> 24 == 255 ? p : over(p, to[i + j]);
        }
      }
    } else {
      /* shortcut: scaled or viewed blends still read the guest's memory a pixel
       * at a time, change it when one shows up in a profile. */
      for (int i = 0; i < count; i++) {
        const int64_t x = area.x1 - at.x1 + i;
        const uint32_t p =
            to_rgba(from[viewed ? (part_x + x * part_w / width) / 256
                                : x * from_scale / to_scale]);
        to[i] = opaque ? p | 0xff000000u : p >> 24 == 255 ? p : over(p, to[i]);
      }
    }
  }
  if (buffer->shm)
    wl_shm_buffer_end_access(buffer->shm);
}

/* The lowest of them, from first on, that MAX_STACK lets be drawn. */
static int lowest(const struct placed *placed, int first, int count,
                  struct rect area) {
  int64_t left = (int64_t)MAX_STACK * (area.x2 - area.x1) * (area.y2 - area.y1);
  for (int i = count - 1; i >= first; i--) {
    const struct placed *p = &placed[i];
    const struct rect r = rect_intersect(
        area,
        (struct rect){p->x, p->y,
                      p->x + to_panel(surface_width(p->surface), p->scale),
                      p->y + to_panel(surface_height(p->surface), p->scale)});
    left -= (int64_t)(r.x2 - r.x1) * (r.y2 - r.y1);
    if (left < 0)
      return i + 1;
  }
  return first;
}

void render(struct server *server, uint32_t *pixels, int stride,
            struct rect damage) {
  damage = rect_intersect(
      damage, (struct rect){0, 0, server->panel->width, server->panel->height});
  int count;
  const struct placed *placed = scene(server, &count, NULL);
  const int black = black_below(placed, count);
  /* A larger picture is drawn up to two of its pixels past the damage
   * (picture_rect()), and what covers just the damage may end before them. */
  const int past = server->panel->density == 100 ? 0 : 2;
  const struct rect drawn = rect_intersect(
      (struct rect){damage.x1 - past, damage.y1 - past, damage.x2 + past,
                    damage.y2 + past},
      (struct rect){0, 0, server->panel->width, server->panel->height});
  const int seen = first_seen(placed, count, black, drawn),
            covers = seen > 0 ? seen - 1 : 0,
            first = lowest(placed, covers, count, drawn);
  bool blends = false;
  for (int i = first; i < count; i++)
    blends |= !placed[i].surface->current.buffer->opaque && i > black;
  /* Blending reads what is under it. The panel's memory can be uncached (the
   * S10's is): a read there goes to DRAM, and a desktop took 400 ms a frame.
   * So a blend is drawn in our own memory, and the panel's is only written. */
  uint32_t *to = pixels;
  int to_stride = stride;
  /* From here on in the picture's pixels. */
  const int density = server->panel->density,
            width = panel_pixels(server->panel->width, density),
            height = panel_pixels(server->panel->height, density);
  damage = picture_rect(server->panel, damage);
  if (blends && !rect_empty(damage)) {
    const size_t size = (size_t)width * (size_t)height;
    static bool said;
    if (server->blend_size < size) {
      uint32_t *grown = realloc(server->blend, size * 4);
      if (grown) {
        server->blend = grown;
        server->blend_size = size;
      } else if (!said) {
        server_log("blending in the panel's own memory: no memory for a %dx%d "
                   "picture of ours",
                   width, height);
        said = true;
      }
    }
    if (server->blend_size >= size) {
      to = server->blend;
      to_stride = width;
    }
  }
  if (seen == 0 || first > covers)
    for (int y = damage.y1; y < damage.y2; y++)
      for (int x = damage.x1; x < damage.x2; x++)
        to[(size_t)y * (size_t)to_stride + (size_t)x] = 0xff000000u;
  const int64_t until = now_ms() + COPY_FENCE_MS; /* for all of them */
  for (int i = first; i < count; i++)
    draw_surface(&placed[i],
                 placed[i].surface->current.buffer->opaque || i <= black, to,
                 to_stride, damage, density, until);
  if (to != pixels)
    for (int y = damage.y1; y < damage.y2; y++)
      memcpy(pixels + (size_t)y * (size_t)stride + damage.x1,
             to + (size_t)y * (size_t)to_stride + damage.x1,
             (size_t)(damage.x2 - damage.x1) * 4);
}

void render_alone(const struct placed *placed, int count, uint32_t *pixels,
                  int width, int height, int x, int y, int density) {
  memset(pixels, 0, (size_t)width * (size_t)height * 4);
  const int64_t until = now_ms() + COPY_FENCE_MS;
  for (int i =
           lowest(placed, 0, count, (struct rect){x, y, x + width, y + height});
       i < count; i++) {
    struct placed moved = placed[i];
    moved.x -= x;
    moved.y -= y;
    draw_surface(&moved, moved.surface->current.buffer->opaque, pixels, width,
                 (struct rect){0, 0, width, height}, density, until);
  }
}
