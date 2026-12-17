/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "zygone.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BITS (8 * sizeof(long))

static bool has_bit(const unsigned long *bits, unsigned int bit) {
  return bits[bit / BITS] >> bit % BITS & 1;
}

bool input_open(struct input *input, bool grab) {
  *input = (struct input){.touch = -1};
  for (int i = 0; i < 64; i++) {
    char path[32];
    snprintf(path, sizeof(path), "/dev/input/event%d", i);
    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      continue;
    unsigned long abs[ABS_CNT / BITS + 1] = {0}, key[KEY_CNT / BITS + 1] = {0};
    unsigned long prop[INPUT_PROP_CNT / BITS + 1] = {0};
    struct input_absinfo x, y;
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(key)), key);
    ioctl(fd, EVIOCGPROP(sizeof(prop)), prop);
    if (input->touch < 0 && has_bit(abs, ABS_MT_POSITION_X) &&
        has_bit(prop, INPUT_PROP_DIRECT) &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &x) == 0 &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &y) == 0) {
      input->touch = fd;
      input->max_x = x.maximum;
      input->max_y = y.maximum;
    } else if (input->key_count < MAX_KEYS && has_bit(key, KEY_VOLUMEDOWN)) {
      input->keys[input->key_count++] = fd;
    } else {
      close(fd);
    }
  }
  /* Never take the touchscreen when there would be no key to get it back with.
   */
  if (input->touch < 0 || input->key_count == 0 ||
      (grab && ioctl(input->touch, EVIOCGRAB, 1) < 0)) {
    if (input->touch >= 0)
      close(input->touch);
    input->touch = -1;
    return false;
  }
  return true;
}

void input_close(struct input *input) {
  if (input->touch >= 0) {
    ioctl(input->touch, EVIOCGRAB,
          0); /* the screen process may still hold a copy */
    close(input->touch);
  }
  for (int i = 0; i < input->key_count; i++)
    close(input->keys[i]);
  *input = (struct input){.touch = -1};
}

bool input_volume_down(int key_fd) {
  struct input_event events[16];
  const ssize_t size = read(key_fd, events, sizeof(events));
  for (size_t i = 0; size > 0 && i < (size_t)size / sizeof(events[0]); i++)
    if (events[i].type == EV_KEY && events[i].code == KEY_VOLUMEDOWN &&
        events[i].value == 1)
      return true;
  return false;
}
