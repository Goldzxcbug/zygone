/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Shows a GPU's picture without copying it: the panel gets the client's own
 * memory. That works for what covers the panel: a desktop's window, and the
 * surfaces a newer KWin puts under and over it. */
#include "internal.h"

#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CURSOR_SIZE 512

/* Says how the desktop goes to the panel, each time that changes: the log is
 * all a report brings, and a copy that says nothing costs days. */
static void decide(const char *format, ...)
    __attribute__((format(printf, 1, 2)));
static void decide(const char *format, ...) {
  static char said[200];
  char now[sizeof(said)];
  va_list args;
  va_start(args, format);
  vsnprintf(now, sizeof(now), format, args);
  va_end(args);
  if (strcmp(now, said) != 0) {
    snprintf(said, sizeof(said), "%s", now);
    server_log("%s", now);
  }
}

static void *adopted(struct server *server, struct dmabuf *dmabuf) {
  if (!dmabuf->asked) {
    dmabuf->asked = true;
    dmabuf->panel = server->panel;
    dmabuf->picture = server->panel->adopt(
        server->panel, dmabuf->fd, dmabuf->pixels == dmabuf->map, dmabuf->width,
        dmabuf->height, dmabuf->stride);
  }
  return dmabuf->picture;
}

static int drawn(int fd, uint32_t mask, void *data) {
  (void)fd;
  (void)mask;
  struct dmabuf *dmabuf = data;
  wl_event_source_remove(dmabuf->drawing);
  dmabuf->drawing = NULL;
  server_damage_all(dmabuf->server);
  return 0;
}

/* A GPU that puts its fence on the dma-buf (implicit sync) may still be
 * drawing it: shown now, it would be half drawn. The dma-buf polls readable
 * once the fence signals, at once where there is none. The panel keeps the
 * last picture until then, for FENCE_MS at most, and nobody waits. */
bool direct_drawn(struct server *server, struct dmabuf *dmabuf, int fence) {
  struct pollfd done = {.fd = fence, .events = POLLIN};
  if (dmabuf->drawing)
    return false;
  if (poll(&done, 1, 0) != 0)
    return true; /* drawn, or a dma-buf that cannot tell */
  dmabuf->server = server;
  dmabuf->drawing = wl_event_loop_add_fd(server->loop, fence, WL_EVENT_READABLE,
                                         drawn, dmabuf);
  return !dmabuf->drawing;
}

/* No new picture for FENCE_MS, as a guest's GPU has not finished one: a GPU
 * that takes longer hangs, or the guest made that fence itself. Counted from
 * the last picture that went out, not from this one, or a client with a new
 * one now and then would keep the panel still for good. */
int direct_give_up(void *data) {
  struct server *server = data;
  server->gave_up = true;
  server_damage_all(server);
  return 0;
}

/* A picture went out, so the next may take as long again. */
static void went_out(struct server *server) {
  if (server->undrawn)
    wl_event_source_timer_update(server->undrawn_timer, 0);
  server->undrawn = server->gave_up = false;
}

/* The panel still reads the last pictures until it says otherwise. */
static void replace(struct server *server, const struct group *next) {
  server->leaving[server->leaving_count++] = server->front;
  server->front = *next;
  for (int i = 0; i < next->count; i++)
    next->buffers[i]->holds++;
}

static bool same_rect(struct rect a, struct rect b) {
  return a.x1 == b.x1 && a.y1 == b.y1 && a.x2 == b.x2 && a.y2 == b.y2;
}

/* Whether the panel already shows this, as the last show() put it. By serial:
 * a buffer given back early can be freed, and the next can get its address. */
static bool shown_already(const struct server *server,
                          const struct shown *stack, int count) {
  if (server->resend || server->places_count != count)
    return false;
  for (int i = 0; i < count; i++) {
    const struct shown *was = &server->places[i], *is = &stack[i];
    if (was->serial != is->serial || was->picture != is->picture ||
        !same_rect(was->from, is->from) || !same_rect(was->to, is->to) ||
        was->opaque != is->opaque)
      return false;
  }
  return true;
}

static void drop(struct group *group) {
  for (int i = 0; i < group->count; i++)
    buffer_drop(group->buffers[i]);
  group->count = 0;
}

/* Waits for the panel's GPU to be done with what it copied. A GPU that takes
 * longer hangs: the guest gets it back all the same, and the log says so. */
static void read_wait(struct server *server) {
  struct pollfd done = {.fd = server->reading_fence, .events = POLLIN};
  if (poll(&done, 1, FENCE_MS) <= 0)
    server_log("the panel's GPU did not copy the guest's picture in %d ms: it "
               "gets it back anyway",
               FENCE_MS);
}

/* The panel's GPU is done with what it copied: the guest may draw into it. */
static void read_done(struct server *server) {
  if (server->reading_source)
    wl_event_source_remove(server->reading_source);
  server->reading_source = NULL;
  if (server->reading_fence >= 0)
    close(server->reading_fence);
  server->reading_fence = -1;
  drop(&server->reading);
}

static int was_read(int fd, uint32_t mask, void *data) {
  (void)fd;
  (void)mask;
  struct server *server = data;
  read_done(server);
  if (server->waiting && server->leaving_count < MAX_LEAVING) {
    server->waiting = false;
    server_schedule_frame(server);
  }
  return 0;
}

static int released(int fd, uint32_t mask, void *data) {
  (void)mask;
  struct server *server = data;
  char done[MAX_LEAVING];
  const ssize_t count = read(fd, done, sizeof(done));
  for (ssize_t i = 0; i < count && server->leaving_count > 0; i++) {
    drop(&server->leaving[0]);
    server->leaving_count--;
    for (int j = 0; j < server->leaving_count; j++)
      server->leaving[j] = server->leaving[j + 1];
  }
  if (server->waiting && server->leaving_count < MAX_LEAVING) {
    server->waiting = false;
    server_schedule_frame(server);
  }
  return 0;
}

static void show_cursor(struct server *server, const struct placed *placed,
                        int count) {
  static uint32_t pixels[CURSOR_SIZE * CURSOR_SIZE];
  struct panel *panel = server->panel;
  if (count == 0) {
    panel->cursor(panel, NULL, 0, 0, 0, 0, 1);
    return;
  }
  struct rect box = {0};
  for (int i = 0; i < count; i++) {
    const struct placed *p = &placed[i];
    box = rect_union(
        box,
        (struct rect){p->x, p->y,
                      p->x + to_panel(surface_width(p->surface), p->scale),
                      p->y + to_panel(surface_height(p->surface), p->scale)});
  }
  const int zoom = panel->zoom,
            most = panel_pixels(box.x2 - box.x1 > box.y2 - box.y1
                                    ? box.x2 - box.x1
                                    : box.y2 - box.y1,
                                zoom);
  /* A large one is better stretched than cut off. */
  const int density =
                zoom > 100 && most <= CURSOR_SIZE && any_dense(placed, count)
                    ? zoom
                    : 100,
            w = panel_pixels(box.x2 - box.x1, density),
            h = panel_pixels(box.y2 - box.y1, density),
            width = w < CURSOR_SIZE ? w : CURSOR_SIZE,
            height = h < CURSOR_SIZE ? h : CURSOR_SIZE;
  if (server->cursor_changed)
    render_alone(placed, count, pixels, width, height, box.x1, box.y1, density);
  panel->cursor(panel, server->cursor_changed ? pixels : NULL, width, height,
                box.x1, box.y1, density / 100.0);
  server->cursor_changed = false;
}

/* The part of the buffer that the surface shows, in its pixels, or false when
 * its viewport cuts a pixel: Android takes whole ones, render() 256ths. */
static bool part_of(const struct surface *surface, struct rect *part) {
  const struct buffer *buffer = surface->current.buffer;
  const struct view *view = &surface->current.view;
  const int64_t scale = surface->current.scale;
  if (view->width <= 0) {
    *part = (struct rect){0, 0, buffer->width, buffer->height};
    return true;
  }
  const int64_t x = view->x * scale, y = view->y * scale,
                w = view->width * scale, h = view->height * scale;
  if (x % 256 || y % 256 || w % 256 || h % 256)
    return false;
  *part = (struct rect){(int)(x / 256), (int)(y / 256), (int)((x + w) / 256),
                        (int)((y + h) / 256)};
  return true;
}

/* The next frame without a copy comes later. Meanwhile the cursor's layer
 * moves over the guest's layers only: over a copied picture, which has the
 * cursor drawn in it, it would be a second one (seen on the S10). With none on
 * the panel, a frame that may be copied is, so the cursor does not stand still;
 * a picture still being drawn may not, as the copy would wait for it. */
static bool later(struct server *server, const struct placed *cursor, int count,
                  bool copy) {
  if (!server->places_count)
    return !copy;
  show_cursor(server, cursor, count);
  return true;
}

bool direct_show(struct server *server) {
  struct panel *panel = server->panel;
  int count, windows;
  const struct placed *placed = scene(server, &count, &windows);
  if (!panel->adopt) {
    decide("the desktop is copied: this panel cannot show a guest's memory");
    return false;
  }
  if (windows == 0)
    return false;
  /* What can be seen: from the topmost surface that covers the space windows
   * are told to fill, above Zygone's keyboard while it is up, and is opaque,
   * or over black, up. Our window is black under all of it, and premultiplied
   * ARGB over black is its own colour, so the bottom one's alpha changes
   * nothing. */
  const int black = black_below(placed, windows),
            told = panel->height - osk_height(server);
  int seen = first_seen(placed, windows, black,
                        (struct rect){0, 0, panel->width, told});
  /* The keyboard lets some of what is under it through: a surface below that
   * reaches under the keyboard is seen, so then the whole panel decides. */
  for (int i = black; i < seen - 1; i++)
    if (placed[i].y +
            to_panel(surface_height(placed[i].surface), placed[i].scale) >
        told) {
      seen = first_seen(placed, windows, black,
                        (struct rect){0, 0, panel->width, panel->height});
      break;
    }
  int bottom = seen > 0 ? seen - 1 : 0;
  if (bottom < black)
    bottom = black; /* single black pixels: the window is black already */
  const int n = windows - bottom;
  if (n == 0) {
    decide("the desktop is copied: it is a single colour");
    return false;
  }
  if (n > MAX_SHOWN) {
    decide("the desktop is copied: %d surfaces over each other, more than %d",
           n, MAX_SHOWN);
    return false;
  }
  struct group next = {.count = n};
  struct shown stack[MAX_SHOWN];
  for (int i = 0; i < n; i++) {
    const struct placed *p = &placed[bottom + i];
    struct buffer *buffer = p->surface->current.buffer;
    struct rect part;
    if (!buffer->dmabuf) {
      decide("the desktop is copied: surface %d of %d (%dx%d) is %s", i + 1, n,
             buffer->width, buffer->height,
             buffer->shm ? "in shared memory, not a GPU's" : "a single colour");
      return false;
    }
    if (!part_of(p->surface, &part)) {
      decide("the desktop is copied: a viewport cuts surface %d of %d inside "
             "a pixel",
             i + 1, n);
      return false;
    }
    void *picture = adopted(server, buffer->dmabuf);
    if (!picture) {
      decide("the desktop is copied: the phone refused surface %d of %d (the "
             "line before says why)",
             i + 1, n);
      return false;
    }
    next.buffers[i] = buffer;
    stack[i] = (struct shown){
        picture,
        buffer->serial,
        buffer->fence,
        part,
        (struct rect){p->x, p->y,
                      p->x + to_panel(surface_width(p->surface), p->scale),
                      p->y + to_panel(surface_height(p->surface), p->scale)},
        i == 0 || buffer->opaque,
        false};
  }

  if (!shown_already(server, stack, n)) {
    int undrawn = 0, late = 0;
    for (int i = 0; i < n; i++)
      if (!direct_drawn(server, next.buffers[i]->dmabuf,
                        next.buffers[i]->dmabuf->fd)) {
        undrawn++;
        next.buffers[i]->late |= server->gave_up;
        late += next.buffers[i]->late;
      }
    /* Not to the panel all the same: its driver may wait for that fence too
     * (drm_gem_plane_helper_prepare_fb()), and all other pictures behind it. */
    if (late) {
      decide("the desktop is copied: the guest's GPU did not finish %d of %d "
             "surfaces in time",
             late, n);
      return false;
    }
    if (undrawn) {
      if (!server->undrawn)
        wl_event_source_timer_update(server->undrawn_timer, FENCE_MS);
      server->undrawn = true;
      return later(server, placed + windows, count - windows, false);
    }
    if (server->leaving_count == MAX_LEAVING) {
      server->waiting = true; /* the panel is behind, released() goes on */
      return later(server, placed + windows, count - windows, true);
    }
    /* What it copied last time may still be read: the next frame comes when
     * was_read() says it is done, as for released(). */
    if (server->reading.count) {
      struct pollfd done = {.fd = server->reading_fence, .events = POLLIN};
      if (poll(&done, 1, 0) <= 0) {
        server->waiting = true;
        return later(server, placed + windows, count - windows, true);
      }
      read_done(server);
    }
    int read = -1;
    if (!panel->show(panel, stack, n, &read)) {
      decide("the desktop is copied: the panel did not take %d surface%s", n,
             n > 1 ? "s" : "");
      return false;
    }
    /* What it shows as it is, it reads until it gives it back. What it
     * copied, until its GPU is done. */
    struct group kept = {0}, copied = {0};
    for (int i = 0; i < n; i++) {
      struct group *in = stack[i].copied ? &copied : &kept;
      in->buffers[in->count++] = next.buffers[i];
      next.buffers[i]->fence = -1;
      server->places[i] = stack[i];
    }
    server->places_count = n;
    server->resend = false;
    replace(server, &kept);
    if (copied.count && read >= 0) {
      server->reading = copied;
      for (int i = 0; i < copied.count; i++)
        copied.buffers[i]->holds++;
      server->reading_fence = read;
      server->reading_source = wl_event_loop_add_fd(
          server->loop, read, WL_EVENT_READABLE, was_read, server);
      if (!server->reading_source) {
        read_wait(server);
        read_done(server);
      }
    } else if (read >= 0) {
      close(read);
    }
  }
  went_out(server);
  int copies = 0;
  for (int i = 0; i < n; i++)
    copies += server->places[i].copied;
  if (n > 1 && copies)
    decide("the desktop is shown as %d layers, %d of them drawn by our GPU "
           "into RGBA_8888 first",
           n, copies);
  else if (n > 1)
    decide("the desktop is shown as %d layers", n);
  else
    decide(next.buffers[0]->opaque
               ? "the desktop is shown as it is"
               : "the desktop is shown as it is: ARGB8888 over black, as if "
                 "opaque");
  show_cursor(server, placed + windows, count - windows);
  scene_presented(server, true);
  return true;
}

void direct_hide(struct server *server) {
  went_out(server);
  if (!server->places_count)
    return;
  if (server->leaving_count == MAX_LEAVING) {
    server_damage_all(server); /* once more, a little later */
    return;
  }
  server->panel->cursor(server->panel, NULL, 0, 0, 0, 0, 1);
  int read = -1;
  server->panel->show(server->panel, NULL, 0, &read);
  if (read >= 0)
    close(read);
  server->places_count = 0;
  replace(server, &(struct group){0});
  server->cursor_changed = true;
}

void direct_init(struct server *server) {
  server->cursor_changed = true;
  server->reading_fence = -1;
  if (server->panel->adopt)
    server->released_source =
        wl_event_loop_add_fd(server->loop, server->panel->released_fd,
                             WL_EVENT_READABLE, released, server);
}

void direct_finish(struct server *server) {
  if (server->released_source)
    wl_event_source_remove(server->released_source);
  read_done(server);
  drop(&server->front);
  for (int i = 0; i < server->leaving_count; i++)
    drop(&server->leaving[i]);
}
