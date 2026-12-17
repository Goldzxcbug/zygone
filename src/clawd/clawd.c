/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "clawd.h"

#include "font.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

#define COLS 17
#define ROWS 5

/* '#' body, 'o' eye, '.' background. A cell is a terminal half-block: 5 wide,
 * 12 tall. */
static const char *const body[ROWS] = {
    "..#############..", "..##o#######o##..", "#################",
    "..#############..", "..#.#.......#.#..",
};
static const char *const legs_mid_step = "...#.#.....#.#...";

#define BACKGROUND 0x1e1e1eu
#define BODY 0xd77757u
#define EYE 0x000000u
#define BRIGHT 0xe8e6e3u
#define DIM 0x8c8a87u

struct clawd {
  struct wl_compositor *compositor;
  struct wl_shm *shm;
  struct xdg_wm_base *base;
  struct wl_surface *surface;
  struct frame_buffer {
    struct wl_buffer *buffer;
    uint32_t *pixels;
    bool busy;
  } buffers[3];
  int width, height, frames;
  long long start_ms, length_ms;
  const char *waiting_for;
  bool failed, covered;
};

static long long now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

static void fill(const struct clawd *c, uint32_t *pixels, int x, int y,
                 int width, int height, uint32_t colour) {
  for (int row = y < 0 ? 0 : y; row < y + height && row < c->height; row++)
    for (int col = x; col < x + width && col < c->width; col++)
      pixels[(size_t)row * (size_t)c->width + (size_t)col] = colour;
}

/* One line of capitals at the left margin, dots of size, or smaller if it would
 * not fit. Returns its bottom. */
static int write_line(const struct clawd *c, uint32_t *pixels, int y, int size,
                      uint32_t colour, const char *text) {
  const int margin = c->width / 27, length = (int)strnlen(text, 64);
  const int most = (c->width - 2 * margin) / (6 * (length ? length : 1));
  if (size > most)
    size = most;
  for (int i = 0; i < length; i++) {
    char letter = text[i];
    if (letter >= 'a' && letter <= 'z')
      letter -= 'a' - 'A';
    if (letter < ' ' || letter > '_')
      letter = '?';
    for (int dot = 0; dot < 5 * 7; dot++)
      if (font[letter - ' '][dot / 7] >> dot % 7 & 1)
        fill(c, pixels, margin + (i * 6 + dot / 7) * size, y + dot % 7 * size,
             size, size, colour);
  }
  return y + 7 * size;
}

static void draw_splash(const struct clawd *c, uint32_t *pixels, int floor_y,
                        int floor_width) {
  const int unit = c->width / 27, size = c->width / 180;
  fill(c, pixels, 0, floor_y, floor_width, unit / 4, BRIGHT);
  write_line(c, pixels, 3 * unit, size, DIM, "Zygone");
  const int y =
      write_line(c, pixels, floor_y + 2 * unit, size, DIM, "waiting for");
  write_line(c, pixels, y + unit, 2 * size, BRIGHT, c->waiting_for);
  write_line(c, pixels, c->height - 4 * unit, size, DIM,
             "Hold Volume Down: Android");
}

static void draw(const struct clawd *c, uint32_t *pixels, long long ms) {
  const int width = c->width, height = c->height;
  const int cell_w = width / 27, cell_h = cell_w * 12 / 5;
  const int floor_width =
      c->waiting_for && ms < c->length_ms
          ? (int)(width * (c->length_ms - ms) / c->length_ms)
          : width;
  const int range =
      floor_width > COLS * cell_w ? floor_width - COLS * cell_w : 0;

  /* walk: there and back in 8 s; hop: 0.5 s each, one leg swap per hop; blink:
   * 150 ms every 3 s */
  const int walk = (int)(ms % 8000);
  const int left = range * (walk < 4000 ? walk : 8000 - walk) / 4000;
  const int hop = (int)(ms % 500);
  const int top = (height - ROWS * cell_h) / 2 -
                  cell_h * 4 * hop * (500 - hop) / (500 * 500);
  const bool blink = ms % 3000 < 150;

  for (int y = 0; y < height; y++) {
    uint32_t *line = pixels + (size_t)y * (size_t)width;
    const int row = y < top || cell_h == 0 ? ROWS : (y - top) / cell_h;
    if (row < ROWS && y > top && (y - top) % cell_h != 0) {
      memcpy(line, line - width,
             (size_t)width * 4); /* every line of a cell is the same */
      continue;
    }
    for (int x = 0; x < width; x++)
      line[x] = BACKGROUND;
    if (row >= ROWS)
      continue;
    const char *cells =
        row == ROWS - 1 && ms / 500 % 2 ? legs_mid_step : body[row];
    for (int x = 0; x < COLS * cell_w; x++)
      if (cells[x / cell_w] != '.')
        line[left + x] = cells[x / cell_w] == 'o' && !blink ? EYE : BODY;
  }
  if (c->waiting_for)
    draw_splash(c, pixels, (height + ROWS * cell_h) / 2, floor_width);
}

static void buffer_release(void *data, struct wl_buffer *buffer) {
  (void)buffer;
  ((struct frame_buffer *)data)->busy = false;
}

static const struct wl_buffer_listener buffer_listener = {.release =
                                                              buffer_release};

static bool make_buffers(struct clawd *c) {
  const size_t size = (size_t)c->width * (size_t)c->height * 4,
               total = size * 3;
  if (total > INT32_MAX)
    return false;
  const int fd = memfd_create("clawd", MFD_CLOEXEC);
  if (fd < 0 || ftruncate(fd, (off_t)total) < 0) {
    perror("memfd");
    return false;
  }
  uint32_t *pixels =
      mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if (pixels == MAP_FAILED) {
    perror("mmap");
    close(fd);
    return false;
  }
  struct wl_shm_pool *pool = wl_shm_create_pool(c->shm, fd, (int)total);
  for (int i = 0; i < 3; i++) {
    c->buffers[i].pixels = pixels + (size_t)i * size / 4;
    c->buffers[i].buffer = wl_shm_pool_create_buffer(
        pool, (int)((size_t)i * size), c->width, c->height, c->width * 4,
        WL_SHM_FORMAT_XRGB8888);
    wl_buffer_add_listener(c->buffers[i].buffer, &buffer_listener,
                           &c->buffers[i]);
  }
  wl_shm_pool_destroy(pool);
  close(fd);
  return true;
}

static void show_frame(struct clawd *c);

static void frame_done(void *data, struct wl_callback *callback,
                       uint32_t time) {
  (void)time;
  wl_callback_destroy(callback);
  show_frame(data);
}

static const struct wl_callback_listener frame_listener = {.done = frame_done};

static void show_frame(struct clawd *c) {
  struct frame_buffer *free_buffer = NULL;
  for (int i = 0; i < 3 && !free_buffer; i++)
    if (!c->buffers[i].busy)
      free_buffer = &c->buffers[i];
  if (free_buffer) {
    draw(c, free_buffer->pixels, now_ms() - c->start_ms);
    free_buffer->busy = true;
    wl_surface_attach(c->surface, free_buffer->buffer, 0, 0);
    wl_surface_damage_buffer(c->surface, 0, 0, INT32_MAX, INT32_MAX);
    c->frames++;
  }
  wl_callback_add_listener(wl_surface_frame(c->surface), &frame_listener, c);
  wl_surface_commit(c->surface);
}

static void toplevel_configure(void *data, struct xdg_toplevel *toplevel,
                               int width, int height, struct wl_array *states) {
  (void)toplevel;
  struct clawd *c = data;
  const uint32_t *state;
  c->covered = true;
  wl_array_for_each(state, states) if (*state == XDG_TOPLEVEL_STATE_ACTIVATED)
      c->covered = false;
  if (!c->buffers[0].buffer && width > 0 && height > 0) {
    c->width = width;
    c->height = height;
  }
}

static void toplevel_close(void *data, struct xdg_toplevel *toplevel) {
  (void)toplevel;
  ((struct clawd *)data)->failed = true;
}

static const struct xdg_toplevel_listener toplevel_listener = {
    .configure = toplevel_configure, .close = toplevel_close};

static void surface_configure(void *data, struct xdg_surface *surface,
                              uint32_t serial) {
  struct clawd *c = data;
  xdg_surface_ack_configure(surface, serial);
  if (c->buffers[0].buffer)
    return;
  if (c->width < 27 || !make_buffers(c)) {
    c->failed = true;
    return;
  }
  c->start_ms = now_ms();
  show_frame(c);
}

static const struct xdg_surface_listener surface_listener = {
    .configure = surface_configure};

static void ping(void *data, struct xdg_wm_base *base, uint32_t serial) {
  (void)data;
  xdg_wm_base_pong(base, serial);
}

static const struct xdg_wm_base_listener base_listener = {.ping = ping};

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
  struct clawd *c = data;
  if (!strcmp(interface, wl_compositor_interface.name) && version >= 4)
    c->compositor =
        wl_registry_bind(registry, name, &wl_compositor_interface, 4);
  else if (!strcmp(interface, wl_shm_interface.name))
    c->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
  else if (!strcmp(interface, xdg_wm_base_interface.name))
    c->base = wl_registry_bind(registry, name, &xdg_wm_base_interface, 1);
}

static void global_remove(void *data, struct wl_registry *registry,
                          uint32_t name) {
  (void)data;
  (void)registry;
  (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = global, .global_remove = global_remove};

int clawd_run(const char *socket, int seconds, const char *waiting_for) {
  struct clawd c = {.length_ms = seconds * 1000LL, .waiting_for = waiting_for};
  struct wl_display *display = wl_display_connect(socket);
  if (!display) {
    perror(socket);
    return 1;
  }
  wl_registry_add_listener(wl_display_get_registry(display), &registry_listener,
                           &c);
  if (wl_display_roundtrip(display) < 0 || !c.compositor || !c.shm || !c.base) {
    fprintf(stderr, "%s is not a usable Wayland screen\n", socket);
    return 1;
  }
  xdg_wm_base_add_listener(c.base, &base_listener, &c);
  c.surface = wl_compositor_create_surface(c.compositor);
  struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(c.base, c.surface);
  struct xdg_toplevel *toplevel = xdg_surface_get_toplevel(xdg);
  xdg_surface_add_listener(xdg, &surface_listener, &c);
  xdg_toplevel_add_listener(toplevel, &toplevel_listener, &c);
  xdg_toplevel_set_title(toplevel, "Clawd");
  wl_surface_commit(c.surface);

  while (!c.failed && !(c.waiting_for && c.covered) &&
         (!c.start_ms || now_ms() - c.start_ms < c.length_ms))
    if (wl_display_dispatch(display) < 0) {
      fprintf(stderr, "the screen went away\n");
      return 1;
    }
  const double elapsed = (double)(now_ms() - c.start_ms) / 1000;
  printf("%dx%d, %d frames, %.1f fps\n", c.width, c.height, c.frames,
         c.frames / elapsed);
  wl_display_disconnect(display);
  return c.failed;
}
