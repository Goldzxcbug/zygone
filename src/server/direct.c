/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Shows a GPU's picture without copying it: the panel gets the client's own
 * memory. That works for a desktop, whose one window hides all else. */
#include "internal.h"

#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CURSOR_SIZE 512

/* Why the top surface is not the whole panel as it is, or NULL. A window at
 * scale N can be up to N - 1 pixels short of the panel. */
static const char *not_covering(const struct server *server,
                                const struct placed *top, char *why,
                                size_t size) {
  const struct surface *surface = top->surface;
  const int width = server->panel->width, height = server->panel->height,
            right = top->x + to_panel(surface_width(surface), top->scale),
            bottom = top->y + to_panel(surface_height(surface), top->scale);
  if (surface->current.scale != top->scale) {
    snprintf(why, size, "its buffer is at scale %d, its window at %d",
             surface->current.scale, top->scale);
    return why;
  }
  if (surface_viewed(surface))
    return "a viewport stretches or crops it";
  if (top->x < 0 || top->y < 0 || right > width || bottom > height ||
      top->x + width - right >= MAX_SCALE ||
      top->y + height - bottom >= MAX_SCALE) {
    snprintf(why, size, "it is %dx%d at %d,%d on a panel of %dx%d",
             right - top->x, bottom - top->y, top->x, top->y, width, height);
    return why;
  }
  return NULL;
}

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

/* Whether the panel already shows this, as the last show() put it. */
static bool shown_already(const struct server *server, const struct group *next,
                          const struct shown *stack) {
  if (server->resend || server->front.count != next->count)
    return false;
  for (int i = 0; i < next->count; i++) {
    const struct shown *was = &server->places[i], *is = &stack[i];
    if (server->front.buffers[i] != next->buffers[i] ||
        was->picture != is->picture || !same_rect(was->from, is->from) ||
        !same_rect(was->to, is->to) || was->opaque != is->opaque)
      return false;
  }
  return true;
}

static void drop(struct group *group) {
  for (int i = 0; i < group->count; i++)
    buffer_drop(group->buffers[i]);
  group->count = 0;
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
  if (!panel->adopt) {
    decide("the desktop is copied: this panel cannot show a guest's memory");
    return false;
  }
  if (windows == 0)
    return false;
  const struct placed *top = &placed[windows - 1];
  struct buffer *buffer = top->surface->current.buffer;
  char why[120];
  const char *reason = NULL;
  if (!buffer->dmabuf) {
    snprintf(why, sizeof(why), "its top surface (%dx%d) is %s", buffer->width,
             buffer->height,
             buffer->shm ? "in shared memory, not a GPU's" : "a single colour");
    reason = why;
  } else if (!buffer->opaque && black_below(placed, windows) < windows - 1) {
    reason = "its buffer has alpha and something other than black is under it";
  } else {
    reason = not_covering(server, top, why, sizeof(why));
  }
  if (reason) {
    decide("the desktop is copied: %s", reason);
    return false;
  }
  void *picture = adopted(server, buffer->dmabuf);
  if (!picture) {
    decide("the desktop is copied: the phone refused its memory (the line "
           "before says why)");
    return false;
  }

  const struct group next = {{buffer}, 1};
  const struct shown stack[] = {
      {picture,
       buffer->fence,
       {0, 0, buffer->width, buffer->height},
       {top->x, top->y, top->x + buffer->width, top->y + buffer->height},
       true}};
  if (!shown_already(server, &next, stack)) {
    if (!is_drawn(server, buffer->dmabuf)) {
      show_cursor(server, placed + windows, count - windows);
      return true;
    }
    if (server->leaving_count == MAX_LEAVING) {
      server->waiting = true; /* the panel is behind, released() goes on */
      show_cursor(server, placed + windows, count - windows);
      return true;
    }
    if (!panel->show(panel, stack, next.count)) {
      decide("the desktop is copied: the panel did not take it");
      return false;
    }
    buffer->fence = -1;
    memcpy(server->places, stack, sizeof(stack));
    server->resend = false;
    replace(server, &next);
  }
  decide(buffer->opaque ? "the desktop is shown as it is"
                        : "the desktop is shown as it is: ARGB8888 over black, "
                          "as if opaque");
  show_cursor(server, placed + windows, count - windows);
  scene_presented(server, true);
  return true;
}

void direct_hide(struct server *server) {
  if (!server->front.count)
    return;
  if (server->leaving_count == MAX_LEAVING) {
    server_damage_all(server); /* once more, a little later */
    return;
  }
  server->panel->cursor(server->panel, NULL, 0, 0, 0, 0);
  server->panel->show(server->panel, NULL, 0);
  replace(server, &(struct group){0});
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
  drop(&server->front);
  for (int i = 0; i < server->leaving_count; i++)
    drop(&server->leaving[i]);
}
