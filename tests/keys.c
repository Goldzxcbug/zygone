/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The buttons as zygone reads them, from pipes: a phone's, and a headset's that
 * is pulled out. usage: keys */
#include "zygone.h"

#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

static int failed;

static void expect(const char *what, bool got, bool want) {
  if (got == want)
    return;
  fprintf(stderr, "%s: got %d, wanted %d\n", what, got, want);
  failed = 1;
}

static void send(int fd, int value) {
  const struct input_event event = {
      .type = EV_KEY, .code = KEY_VOLUMEDOWN, .value = value};
  if (write(fd, &event, sizeof(event)) < 0)
    failed = 1;
}

int main(void) {
  int headset[2], phone[2];
  if (pipe(headset) < 0 || pipe(phone) < 0)
    return 1;
  struct input input = {.touch = -1,
                        .watch = -1,
                        .keys = {headset[0], phone[0]},
                        .key_count = 2,
                        .clones = {-1, -1}};
  send(headset[1], 1);
  expect("its Volume Down", input_pressed(&input, 0).volume_down, true);
  close(headset[1]);
  expect("pulled out while it is held: nobody holds it",
         input_pressed(&input, 0).volume_down_released, true);
  struct pollfd fd = {.fd = input.keys[0], .events = POLLIN};
  expect("and it wakes nobody again", poll(&fd, 1, 0) > 0, false);

  send(phone[1], 1);
  send(phone[1], 0);
  send(phone[1], 1);
  struct pressed pressed = input_pressed(&input, 1);
  expect("the phone's own, a tap and then a hold, read at once",
         pressed.volume_down, true);
  expect("it is held", pressed.volume_down_released, false);
  send(phone[1], 0);
  pressed = input_pressed(&input, 1);
  expect("until it is let go", pressed.volume_down_released, true);
  return failed;
}
