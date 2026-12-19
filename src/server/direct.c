/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Shows a GPU's picture without copying it: the panel gets the client's own
 * memory. That works for a desktop, whose one window hides all else. */
#include "internal.h"

#include <poll.h>
#include <stdlib.h>
#include <unistd.h>

#define CURSOR_SIZE 512

/* A window at scale N can be up to N - 1 pixels short of the panel. */
static bool covers(const struct server *server, const struct placed *top) {
  const struct surface *surface = top->surface;
  const int right = top->x + to_panel(surface_width(surface), top->scale),
            bottom = top->y + to_panel(surface_height(surface), top->scale);
  return surface->current.scale == top->scale && !surface_viewed(surface) &&
         top->x >= 0 && top->y >= 0 && right <= server->panel->width &&
         bottom <= server->panel->height &&
         top->x + server->panel->width - right < MAX_SCALE &&
         top->y + server->panel->height - bottom < MAX_SCALE;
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
 * last picture until then, and nobody waits. */
static bool is_drawn(struct server *server, struct dmabuf *dmabuf) {
  struct pollfd done = {.fd = dmabuf->fd, .events = POLLIN};
  if (dmabuf->drawing)
    return false;
  if (poll(&done, 1, 0) != 0)
    return true; /* drawn, or a dma-buf that cannot tell */
  dmabuf->server = server;
  dmabuf->drawing = wl_event_loop_add_fd(server->loop, dmabuf->fd,
                                         WL_EVENT_READABLE, drawn, dmabuf);
  return !dmabuf->drawing;
}

/* The panel still reads the last picture until it says otherwise. */
static void replace(struct server *server, struct buffer *next) {
  server->leaving[server->leaving_count++] = server->front;
  server->front = next;
  if (next)
    next->holds++;
}

static int released(int fd, uint32_t mask, void *data) {
  (void)mask;
  struct server *server = data;
  char done[MAX_LEAVING];
  const ssize_t count = read(fd, done, sizeof(done));
  for (ssize_t i = 0; i < count && server->leaving_count > 0; i++) {
    buffer_drop(server->leaving[0]);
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
    panel->cursor(panel, NULL, 0, 0, 0, 0);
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
  const int width =
                box.x2 - box.x1 < CURSOR_SIZE ? box.x2 - box.x1 : CURSOR_SIZE,
            height =
                box.y2 - box.y1 < CURSOR_SIZE ? box.y2 - box.y1 : CURSOR_SIZE;
  if (server->cursor_changed)
    render_alone(placed, count, pixels, width, height, box.x1, box.y1);
  panel->cursor(panel, server->cursor_changed ? pixels : NULL, width, height,
                box.x1, box.y1);
  server->cursor_changed = false;
}

bool direct_show(struct server *server) {
  struct panel *panel = server->panel;
  int count, windows;
  const struct placed *placed = scene(server, &count, &windows);
  if (!panel->adopt || windows == 0)
    return false;
  const struct placed *top = &placed[windows - 1];
  struct buffer *buffer = top->surface->current.buffer;
  if (!buffer->dmabuf || !buffer->opaque || !covers(server, top))
    return false;
  void *picture = adopted(server, buffer->dmabuf);
  if (!picture)
    return false;

  if (buffer != server->front) {
    if (!is_drawn(server, buffer->dmabuf)) {
      show_cursor(server, placed + windows, count - windows);
      return true;
    }
    if (server->leaving_count == MAX_LEAVING) {
      server->waiting = true; /* the panel is behind, released() goes on */
      show_cursor(server, placed + windows, count - windows);
      return true;
    }
    if (!panel->show(panel, picture, buffer->fence, top->x, top->y,
                     buffer->width, buffer->height))
      return false;
    buffer->fence = -1;
    replace(server, buffer);
  }
  show_cursor(server, placed + windows, count - windows);
  scene_presented(server, true);
  return true;
}

void direct_hide(struct server *server) {
  if (!server->front)
    return;
  if (server->leaving_count == MAX_LEAVING) {
    server_damage_all(server); /* once more, a little later */
    return;
  }
  server->panel->cursor(server->panel, NULL, 0, 0, 0, 0);
  server->panel->show(server->panel, NULL, -1, 0, 0, 0, 0);
  replace(server, NULL);
  server->cursor_changed = true;
}

void direct_init(struct server *server) {
  server->cursor_changed = true;
  if (server->panel->adopt)
    server->released_source =
        wl_event_loop_add_fd(server->loop, server->panel->released_fd,
                             WL_EVENT_READABLE, released, server);
}

void direct_finish(struct server *server) {
  if (server->released_source)
    wl_event_source_remove(server->released_source);
  buffer_drop(server->front);
  for (int i = 0; i < server->leaving_count; i++)
    buffer_drop(server->leaving[i]);
}
