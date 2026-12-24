/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The guest's control pipe, read by settings.c in pieces: each is a byte that
 * says how long it is, and then that. What it asks for is held against a
 * second, slower reading of the same lines: the last setting of each kind. */
#include "fuzz.h"

#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#define KINDS 32
static int got[KINDS], asked; /* -1 for none; how often it asked */

static void setting(void *data, int kind, int value) {
  (void)data;
  MUST(kind >= 0 && kind < KINDS && got[kind] < 0);
  got[kind] = value;
  asked++;
}

/* Every line there is, written out. */
static bool read_slowly(const char *line, size_t length, int *kind,
                        int *value) {
  static const struct {
    const char *name;
    int kind, least, most, by;
  } numbers[] = {{"mouse", CONTROL_MOUSE, MOUSE_LEAST, MOUSE_MOST, 1},
                 {"rotate", CONTROL_TURN, 0, 270, 90},
                 {"scale", CONTROL_ZOOM, ZOOM_LEAST, ZOOM_MOST, 1},
                 {"brightness", CONTROL_BRIGHTNESS, 1, 100, 1}},
    words[] = {{"touchpad off", CONTROL_TOUCHPAD, 0, 0, 1},
               {"touchpad on", CONTROL_TOUCHPAD, 1, 1, 1},
               {"cutout off", CONTROL_CUTOUT, 0, 0, 1},
               {"cutout on", CONTROL_CUTOUT, 1, 1, 1}};
  char one[32];
  if (length > 15)
    return false;
  for (int i = 0; i < 4; i++) {
    if (length == strlen(words[i].name) &&
        !memcmp(line, words[i].name, length)) {
      *kind = words[i].kind;
      *value = words[i].least;
      return true;
    }
    if (length < 2 || line[0] != numbers[i].name[0] ||
        line[1] != numbers[i].name[1])
      continue;
    for (int width = 1; width <= 4; width++)
      for (int n = numbers[i].least; n <= numbers[i].most; n += numbers[i].by) {
        const int size =
            snprintf(one, sizeof(one), "%s %0*d", numbers[i].name, width, n);
        if ((size_t)size == length && !memcmp(line, one, length)) {
          *kind = numbers[i].kind;
          *value = n;
          return true;
        }
      }
  }
  return false;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  static char all[65536];
  size_t used = 0;
  int ends[2];
  struct server server = {.events = {.setting = setting}};
  if (size > sizeof(all))
    return -1;
  shim_begin(0);
  server.loop = wl_event_loop_create();
  MUST(pipe2(ends, O_CLOEXEC | O_NONBLOCK) == 0);
  server_settings(&server, ends[0]);
  asked = 0;
  for (int kind = 0; kind < KINDS; kind++)
    got[kind] = -1;
  for (size_t at = 0; at < size;) {
    size_t length = data[at++];
    if (length > size - at)
      length = size - at;
    if (length) {
      MUST(write(ends[1], &data[at], length) == (ssize_t)length);
      memcpy(&all[used], &data[at], length);
      used += length;
      at += length;
      wl_event_loop_dispatch(server.loop, 0);
    }
  }
  close(ends[1]); /* the end, which must not come again and again */
  wl_event_loop_dispatch(server.loop, 0);
  MUST(!server.settings && !asked); /* they are gathered: the clock stood */
  shim_later(1000);
  wl_event_loop_dispatch(server.loop, 0);
  wl_event_source_remove(server.settings_timer);
  wl_event_loop_destroy(server.loop);
  close(ends[0]);
  shim_end();

  int last[KINDS], kinds = 0, kind, value;
  for (int i = 0; i < KINDS; i++)
    last[i] = -1;
  size_t from = 0;
  for (size_t i = 0; i < used; i++) {
    if (all[i] != '\n')
      continue;
    if (read_slowly(&all[from], i - from, &kind, &value)) {
      kinds += last[kind] < 0;
      last[kind] = value;
    }
    from = i + 1;
  }
  MUST(kinds == asked && !memcmp(last, got, sizeof(got)));
  return 0;
}
