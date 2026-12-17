/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "zygone.h"

#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define BITS (8 * sizeof(long))

static bool has_bit(const unsigned long *bits, unsigned int bit) {
  return bits[bit / BITS] >> bit % BITS & 1;
}

struct abilities {
  unsigned long abs[ABS_CNT / BITS + 1], key[KEY_CNT / BITS + 1];
  unsigned long rel[REL_CNT / BITS + 1], prop[INPUT_PROP_CNT / BITS + 1];
};

static struct abilities abilities(int fd) {
  struct abilities a = {0};
  ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(a.abs)), a.abs);
  ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(a.key)), a.key);
  ioctl(fd, EVIOCGBIT(EV_REL, sizeof(a.rel)), a.rel);
  ioctl(fd, EVIOCGPROP(sizeof(a.prop)), a.prop);
  return a;
}

/* A touchscreen may claim letters too, for gestures. */
static bool is_keyboard(const struct abilities *a) {
  return has_bit(a->key, KEY_A) && has_bit(a->key, KEY_Z) &&
         has_bit(a->key, KEY_SPACE) && has_bit(a->key, KEY_ENTER) &&
         !has_bit(a->prop, INPUT_PROP_DIRECT);
}

static bool is_mouse(const struct abilities *a) {
  return has_bit(a->rel, REL_X) && has_bit(a->rel, REL_Y) &&
         has_bit(a->key, BTN_LEFT);
}

bool input_open(struct input *input, bool grab) {
  *input = (struct input){.touch = -1, .watch = -1};
  bool volume_down = false;
  for (int i = 0; i < 64; i++) {
    char path[32];
    snprintf(path, sizeof(path), "/dev/input/event%d", i);
    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      continue;
    const struct abilities a = abilities(fd);
    struct input_absinfo x, y;
    const bool direct = has_bit(a.prop, INPUT_PROP_DIRECT);
    if (input->touch < 0 && has_bit(a.abs, ABS_MT_POSITION_X) && direct &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &x) == 0 &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &y) == 0) {
      input->touch = fd;
      input->max_x = x.maximum;
      input->max_y = y.maximum;
    } else if (input->key_count < MAX_KEYS && !direct && !is_keyboard(&a) &&
               (has_bit(a.key, KEY_VOLUMEDOWN) ||
                has_bit(a.key, KEY_VOLUMEUP) || has_bit(a.key, KEY_POWER))) {
      volume_down |= has_bit(a.key, KEY_VOLUMEDOWN);
      input->keys[input->key_count++] = fd;
    } else {
      close(fd);
    }
  }
  /* Never take the touchscreen when there would be no key to get it back with.
   */
  if (input->touch < 0 || !volume_down ||
      (grab && ioctl(input->touch, EVIOCGRAB, 1) < 0)) {
    if (input->touch >= 0)
      close(input->touch);
    input->touch = -1;
    return false;
  }
  if (grab) {
    input->watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    inotify_add_watch(input->watch, "/dev/input",
                      IN_CREATE | IN_ATTRIB | IN_DELETE);
  }
  return true;
}

bool input_new_device(struct input *input, int *fd, bool *keyboard,
                      bool *mouse) {
  char events[4096];
  while (read(input->watch, events, sizeof(events)) > 0) {
  }
  for (int i = input->device_count - 1; i >= 0; i--) {
    if (access(input->devices[i].path, F_OK) != 0) {
      close(input->devices[i].fd);
      input->devices[i] = input->devices[--input->device_count];
    }
  }
  for (int i = 0; i < 64 && input->device_count < MAX_DEVICES; i++) {
    char path[32];
    bool known = false;
    snprintf(path, sizeof(path), "/dev/input/event%d", i);
    for (int d = 0; d < input->device_count; d++)
      known |= !strcmp(input->devices[d].path, path);
    const int device =
        known ? -1 : open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (device < 0)
      continue;
    const struct abilities a = abilities(device);
    *keyboard = is_keyboard(&a);
    *mouse = is_mouse(&a);
    if ((!*keyboard && !*mouse) || ioctl(device, EVIOCGRAB, 1) < 0) {
      close(device);
      continue;
    }
    strcpy(input->devices[input->device_count].path, path);
    input->devices[input->device_count++].fd = device;
    *fd = device;
    return true;
  }
  return false;
}

void input_close(struct input *input) {
  if (input->touch >= 0) {
    ioctl(input->touch, EVIOCGRAB,
          0); /* the screen process may still hold a copy */
    close(input->touch);
  }
  for (int i = 0; i < input->key_count; i++)
    close(input->keys[i]);
  for (int i = 0; i < input->device_count; i++) {
    ioctl(input->devices[i].fd, EVIOCGRAB, 0);
    close(input->devices[i].fd);
  }
  if (input->watch >= 0)
    close(input->watch);
  *input = (struct input){.touch = -1, .watch = -1};
}

struct pressed input_pressed(int key_fd) {
  struct pressed pressed = {0};
  struct input_event events[16];
  const ssize_t size = read(key_fd, events, sizeof(events));
  for (size_t i = 0; size > 0 && i < (size_t)size / sizeof(events[0]); i++) {
    if (events[i].type != EV_KEY)
      continue;
    const bool press = events[i].value == 1;
    pressed.volume_up |= press && events[i].code == KEY_VOLUMEUP;
    pressed.volume_down |= press && events[i].code == KEY_VOLUMEDOWN;
    pressed.volume_down_released |=
        events[i].value == 0 && events[i].code == KEY_VOLUMEDOWN;
    pressed.power |= press && events[i].code == KEY_POWER;
  }
  return pressed;
}
