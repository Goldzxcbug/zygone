/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "control.h"
#include "zygone.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define BITS (8 * sizeof(long))
#define MAX_SLOTS 64
#define LIFT_MS 2000 /* how long fingers may stay before Android gets touch */

static bool has_bit(const unsigned long *bits, unsigned int bit) {
  return bits[bit / BITS] >> bit % BITS & 1;
}

struct abilities {
  unsigned long abs[ABS_CNT / BITS + 1], key[KEY_CNT / BITS + 1];
  unsigned long rel[REL_CNT / BITS + 1], prop[INPUT_PROP_CNT / BITS + 1];
  unsigned long sw[SW_CNT / BITS + 1];
};

static struct abilities abilities(int fd) {
  struct abilities a = {0};
  ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(a.abs)), a.abs);
  ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(a.key)), a.key);
  ioctl(fd, EVIOCGBIT(EV_REL, sizeof(a.rel)), a.rel);
  ioctl(fd, EVIOCGPROP(sizeof(a.prop)), a.prop);
  ioctl(fd, EVIOCGBIT(EV_SW, sizeof(a.sw)), a.sw);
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

/* As udev tells one: for fingers, not for a pen, and not on a screen. */
static bool is_touchpad(const struct abilities *a) {
  return has_bit(a->key, BTN_TOOL_FINGER) && !has_bit(a->key, BTN_TOOL_PEN) &&
         !has_bit(a->prop, INPUT_PROP_DIRECT) && has_bit(a->abs, ABS_MT_SLOT) &&
         has_bit(a->abs, ABS_MT_POSITION_X) &&
         has_bit(a->abs, ABS_MT_POSITION_Y);
}

/* One on the screen, with a device of its own. Where it shares the
 * touchscreen's, it comes as a finger already. */
static bool is_pen(const struct abilities *a) {
  return has_bit(a->prop, INPUT_PROP_DIRECT) && has_bit(a->key, BTN_TOOL_PEN) &&
         has_bit(a->abs, ABS_X) && has_bit(a->abs, ABS_Y) &&
         !has_bit(a->abs, ABS_MT_POSITION_X);
}

/* Both axes, and their lengths in units. False if they cannot be used. */
static bool axes(int fd, const char *what, unsigned int code_x,
                 unsigned int code_y, struct input_absinfo *x,
                 struct input_absinfo *y, int *width, int *height) {
  if (ioctl(fd, EVIOCGABS(code_x), x) < 0 ||
      ioctl(fd, EVIOCGABS(code_y), y) < 0)
    return false;
  if (__builtin_sub_overflow(x->maximum, x->minimum, width) ||
      __builtin_sub_overflow(y->maximum, y->minimum, height) || *width < 1 ||
      *height < 1) {
    printf("a %s with axes from %d to %d and %d to %d is left alone\n", what,
           x->minimum, x->maximum, y->minimum, y->maximum);
    return false;
  }
  return true;
}

/* 0 when the axis does not say. */
static double length_mm(const struct input_absinfo *axis) {
  return axis->resolution > 0
             ? ((double)axis->maximum - axis->minimum) / axis->resolution
             : 0;
}

/* No width if it is not one that can be used. */
static struct touchpad touchpad_of(int fd, const struct abilities *a) {
  struct input_absinfo x, y;
  int width, height;
  if (!is_touchpad(a) || !axes(fd, "touchpad", ABS_MT_POSITION_X,
                               ABS_MT_POSITION_Y, &x, &y, &width, &height))
    return (struct touchpad){0};
  double width_mm = length_mm(&x), height_mm = length_mm(&y);
  /* Some get their unit wrong: one in a tablet's keyboard said 691 mm. Then
   * only its shape is right, and 69x50 is what libinput takes for one that
   * says nothing. */
  if (width_mm < 20 || width_mm > 300 || height_mm < 10 || height_mm > 300) {
    const double says_x = width_mm, says_y = height_mm;
    height_mm = says_x > 0 && says_y > 0 ? 69 * says_y / says_x : 50;
    width_mm = 69;
    printf("a touchpad that says it is %.0fx%.0f mm is taken for %.0fx%.0f\n",
           says_x, says_y, width_mm, height_mm);
  }
  return (struct touchpad){.x = x.minimum,
                           .y = y.minimum,
                           .width = width,
                           .height = height,
                           .width_mm = (float)width_mm,
                           .height_mm = (float)height_mm,
                           .clickpad = has_bit(a->prop, INPUT_PROP_BUTTONPAD),
                           .pressure = has_bit(a->abs, ABS_MT_PRESSURE)};
}

static struct pen pen_of(int fd, const struct abilities *a) {
  struct input_absinfo x, y;
  int width, height;
  if (!is_pen(a) || !axes(fd, "pen", ABS_X, ABS_Y, &x, &y, &width, &height))
    return (struct pen){0};
  return (struct pen){x.minimum, y.minimum, width, height};
}

/* Zygone's own copies of a button device are not the phone's. */
#define CLONE "zygone"

static bool is_clone(int fd) {
  char phys[32] = {0};
  return ioctl(fd, EVIOCGPHYS(sizeof(phys) - 1), phys) >= 0 &&
         !strcmp(phys, CLONE);
}

static void no_clones(struct input *input) {
  for (int i = 0; i < MAX_KEYS; i++)
    input->clones[i] = -1;
}

/* The kernel numbers the first 32 from 0, and goes on at 256. */
static void path_of(int i, char path[32]) {
  snprintf(path, 32, "/dev/input/event%d", i < 32 ? i : i - 32 + 256);
}

bool input_open(struct input *input, bool grab) {
  *input = (struct input){.touch = -1, .watch = -1};
  no_clones(input);
  bool volume_down = false;
  for (int i = 0; i < 64; i++) {
    char path[32];
    path_of(i, path);
    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      continue;
    if (is_clone(fd)) {
      close(fd);
      continue;
    }
    const struct abilities a = abilities(fd);
    struct input_absinfo x, y;
    const bool direct = has_bit(a.prop, INPUT_PROP_DIRECT);
    if (input->touch < 0 && has_bit(a.abs, ABS_MT_POSITION_X) && direct &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &x) == 0 &&
        ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &y) == 0) {
      input->touch = fd;
      input->max_x = x.maximum;
      input->max_y = y.maximum;
      input->pressure = has_bit(a.abs, ABS_MT_PRESSURE);
    } else if (input->key_count < MAX_KEYS && !direct && !is_keyboard(&a) &&
               !is_mouse(&a) && /* input_new_device() takes all of it */
               (has_bit(a.key, KEY_VOLUMEDOWN) ||
                has_bit(a.key, KEY_VOLUMEUP) || has_bit(a.key, KEY_POWER))) {
      volume_down |= has_bit(a.key, KEY_VOLUMEDOWN);
      input->keys[input->key_count++] = fd;
    } else {
      close(fd);
    }
  }
  /* Never take anything when there would be no key to get it back with. A phone
   * whose touchscreen is broken has its mouse still. */
  if (grab && volume_down) {
    input->watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    inotify_add_watch(input->watch, "/dev/input",
                      IN_CREATE | IN_ATTRIB | IN_DELETE);
  }
  if (input->touch < 0 || !volume_down ||
      (grab && ioctl(input->touch, EVIOCGRAB, 1) < 0)) {
    if (input->touch >= 0)
      close(input->touch);
    input->touch = -1;
    return false;
  }
  input->grabbed = grab;
  return true;
}

/* Our own descriptor to write to: the screen process has a copy of the other,
 * and must not be able to touch Android. */
static int to_write(int device) {
  char path[32];
  snprintf(path, sizeof(path), "/proc/self/fd/%d", device);
  return open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
}

/* Before a grab. The Enter of `zygone show` may still be down, and Android,
 * which never hears it lifted then, would go on typing it. */
static void lift_keys(int device) {
  struct abilities down = {0};
  const int fd = to_write(device);
  struct input_event up[2] = {{.type = EV_KEY},
                              {.type = EV_SYN, .code = SYN_REPORT}};
  if (fd < 0)
    return;
  if (ioctl(fd, EVIOCGKEY(sizeof(down.key)), down.key) >= 0)
    for (uint16_t k = 0; k < KEY_CNT; k++) {
      up[0].code = k;
      if (has_bit(down.key, k) && write(fd, up, sizeof(up)) < 0)
        perror("Android was not told that a key is lifted");
    }
  close(fd);
}

/* A key remapper holds the keyboard it reads, and gives us one of its own. Once
 * for each: this is tried again whenever something is plugged in. */
static void refused(struct input *input, int number, const char *path, int fd) {
  const char *why = strerror(errno);
  char name[80] = "?";
  if (input->refused >> number & 1)
    return;
  input->refused |= 1ull << number;
  ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
  printf("%s, \"%s\", is not the guest's: %s\n", path, name, why);
}

bool input_new_device(struct input *input, int *fd, bool *keyboard, bool *mouse,
                      struct touchpad *pad, struct pen *pen) {
  char events[4096];
  while (read(input->watch, events, sizeof(events)) > 0) {
  }
  for (int i = input->device_count - 1; i >= 0; i--) {
    int version;
    /* Not by its path: one plugged in again may have that already. */
    if (ioctl(input->devices[i].fd, EVIOCGVERSION, &version) < 0) {
      close(input->devices[i].fd);
      input->devices[i] = input->devices[--input->device_count];
    }
  }
  for (int i = 0; i < 64 && input->device_count < MAX_DEVICES; i++) {
    char path[32];
    bool known = false;
    path_of(i, path);
    for (int d = 0; d < input->device_count; d++)
      known |= !strcmp(input->devices[d].path, path);
    const int device =
        known ? -1 : open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (device < 0) {
      if (!known)
        input->refused &= ~(1ull << i); /* another one may get its number */
      continue;
    }
    const struct abilities a = abilities(device);
    *keyboard = is_keyboard(&a);
    *mouse = is_mouse(&a);
    *pad = *keyboard || *mouse ? (struct touchpad){0} : touchpad_of(device, &a);
    *pen = *keyboard || *mouse ? (struct pen){0} : pen_of(device, &a);
    const bool wanted = *keyboard || *mouse || pad->width || pen->width;
    if (*keyboard || *mouse) /* input_close() tells Android of the others */
      lift_keys(device);
    if (!wanted || ioctl(device, EVIOCGRAB, 1) < 0) {
      if (wanted)
        refused(input, i, path, device);
      close(device);
      continue;
    }
    input->refused &= ~(1ull << i);
    strcpy(input->devices[input->device_count].path, path);
    input->devices[input->device_count++].fd = device;
    *fd = device;
    return true;
  }
  return false;
}

/* A device as Android knows it: the same name and ids, so the same key layout,
 * with its keys but the volume keys, and its switches: MediaTek's headphone
 * jack has them beside a headset's volume keys, and a cover's may be with the
 * phone's own. -1 if there is no uinput. */
static int clone_of(int fd, const struct abilities *a) {
  const int u = open("/dev/uinput", O_WRONLY | O_NONBLOCK | O_CLOEXEC);
  if (u < 0)
    return -1;
  struct uinput_setup setup = {0};
  ioctl(fd, EVIOCGID, &setup.id);
  ioctl(fd, EVIOCGNAME(sizeof(setup.name) - 1), setup.name);
  bool ok =
      ioctl(u, UI_SET_EVBIT, EV_KEY) == 0 && ioctl(u, UI_SET_PHYS, CLONE) == 0;
  for (unsigned int k = 0; ok && k < KEY_CNT; k++)
    if (has_bit(a->key, k) && k != KEY_VOLUMEUP && k != KEY_VOLUMEDOWN)
      ok = ioctl(u, UI_SET_KEYBIT, k) == 0;
  for (unsigned int s = 0; ok && s < SW_CNT; s++)
    if (has_bit(a->sw, s))
      ok = ioctl(u, UI_SET_EVBIT, EV_SW) == 0 && ioctl(u, UI_SET_SWBIT, s) == 0;
  if (!ok || ioctl(u, UI_DEV_SETUP, &setup) < 0 ||
      ioctl(u, UI_DEV_CREATE) < 0) {
    close(u);
    return -1;
  }
  /* As they are now, or the kernel would drop a switch's next change. Android
   * has heard them from the device itself, and the same again is no news. */
  struct abilities now = {0};
  ioctl(fd, EVIOCGSW(sizeof(now.sw)), now.sw);
  for (uint16_t s = 0; s < SW_CNT; s++) {
    const struct input_event on[] = {{.type = EV_SW, .code = s, .value = 1},
                                     {.type = EV_SYN, .code = SYN_REPORT}};
    if (has_bit(now.sw, s) && write(u, on, sizeof(on)) < 0)
      perror("a switch's state was not copied");
  }
  return u;
}

void input_give_keys(struct input *input) {
  for (int i = 0; i < input->key_count && input->keys_taken; i++) {
    /* Gone, a copy has the kernel lift whatever it held down. */
    if (input->clones[i] >= 0) {
      ioctl(input->clones[i], UI_DEV_DESTROY);
      close(input->clones[i]);
    }
    ioctl(input->keys[i], EVIOCGRAB, 0);
  }
  no_clones(input);
  input->keys_taken = false;
}

bool input_take_keys(struct input *input) {
  if (input->keys_taken)
    return true;
  input->keys_taken = true; /* so input_give_keys() undoes a half */
  for (int i = 0; i < input->key_count; i++) {
    const struct abilities a = abilities(input->keys[i]);
    if (!has_bit(a.key, KEY_VOLUMEUP) && !has_bit(a.key, KEY_VOLUMEDOWN))
      continue;
    bool others = false;
    for (unsigned int k = 0; k < KEY_CNT && !others; k++)
      others = has_bit(a.key, k) && k != KEY_VOLUMEUP && k != KEY_VOLUMEDOWN;
    for (unsigned int s = 0; s < SW_CNT; s++)
      others |= has_bit(a.sw, s);
    if (others && (input->clones[i] = clone_of(input->keys[i], &a)) < 0) {
      input_give_keys(input);
      return false;
    }
    lift_keys(input->keys[i]);
    if (ioctl(input->keys[i], EVIOCGRAB, 1) < 0) {
      input_give_keys(input);
      return false;
    }
  }
  return true;
}

static void wake(int fd, const char *what) {
  static const struct {
    const char *name;
    char on;
  } knobs[] = {{"enabled", '1'}, {"inhibited", '0'}};
  struct stat st;
  if (fstat(fd, &st) < 0)
    return;
  for (size_t i = 0; i < sizeof(knobs) / sizeof(knobs[0]); i++) {
    char path[96], now = 0;
    snprintf(path, sizeof(path), "/sys/dev/char/%u:%u/device/%s",
             major(st.st_rdev), minor(st.st_rdev), knobs[i].name);
    const int knob = open(path, O_RDWR | O_CLOEXEC);
    if (knob < 0)
      continue; /* this kernel has no such switch */
    if (read(knob, &now, 1) == 1 && now != knobs[i].on) {
      const bool done =
          lseek(knob, 0, SEEK_SET) == 0 && write(knob, &knobs[i].on, 1) == 1;
      printf("the %s was switched off (%s): %s\n", what, path,
             done ? "switched on" : "and stays off");
    }
    close(knob);
  }
}

void input_wake_touch(const struct input *input) {
  if (input->touch >= 0)
    wake(input->touch, "touchscreen");
  for (int i = 0; i < input->device_count; i++) {
    const struct abilities a = abilities(input->devices[i].fd);
    if (is_pen(&a))
      wake(input->devices[i].fd, "pen");
  }
}

struct slots {
  uint32_t code;
  int values[MAX_SLOTS];
};

/* How many fingers are on the glass, -1 when it cannot be told. */
static int fingers(int fd, struct slots *ids, int count) {
  *ids = (struct slots){.code = ABS_MT_TRACKING_ID};
  if (ioctl(fd, EVIOCGMTSLOTS(sizeof(*ids)), ids) < 0)
    return -1;
  int down = 0;
  for (int i = 0; i < count; i++)
    down += ids->values[i] >= 0;
  return down;
}

/* The kernel only tells what changes, so Android keeps its own copy of every
 * finger, and that is out of date once we let go: a finger lifted meanwhile is
 * still down for it, and the next one may go into the wrong slot. This writes
 * each empty slot's state again, every value by way of another one, as the
 * kernel drops one that did not change.
 *
 * The driver and we share the kernel's current slot, so a finger that moves
 * meanwhile could end up in another's. The grab is kept until the last one is
 * lifted, which also keeps its lift from being a tap on Android. */
static void give_touch(int touch) {
  const int fd = to_write(touch);
  const struct abilities a = abilities(touch);
  struct input_absinfo slot;
  struct slots ids;
  bool ok = fd >= 0 && ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slot) == 0;
  const int count =
      ok && slot.maximum < MAX_SLOTS ? slot.maximum + 1 : MAX_SLOTS;
  int down = 0;
  for (int i = 0; ok && i < LIFT_MS / 10; i++) {
    if ((down = fingers(fd, &ids, count)) <= 0)
      break;
    usleep(10000);
  }
  ioctl(touch, EVIOCGRAB, 0); /* the screen process may still hold a copy */
  if (down > 0)
    printf("fingers still on the glass, and Android is not told of them: %d\n",
           down);
  ok = ok && down >= 0 && ioctl(fd, EVIOCGABS(ABS_MT_SLOT), &slot) == 0;
  /* From the one after the current slot, to end on that: the kernel names a
   * slot only when it is another one than before. */
  for (int i = 1; ok && i <= count; i++) {
    const int at = (slot.value + i) % count;
    if (ids.values[at] >= 0)
      continue;
    struct input_event events[2 * (ABS_MT_TOOL_Y - ABS_MT_SLOT) + 2] = {
        {.type = EV_ABS, .code = ABS_MT_SLOT, .value = at}};
    size_t n = 1;
    /* The tracking id last: any other axis puts a finger there for Android. */
    for (unsigned int k = ABS_MT_TOUCH_MAJOR; k <= ABS_MT_TOOL_Y + 1; k++) {
      struct slots now = {.code = k > ABS_MT_TOOL_Y ? ABS_MT_TRACKING_ID : k};
      struct input_absinfo range;
      if (k == ABS_MT_TRACKING_ID || !has_bit(a.abs, now.code) ||
          ioctl(fd, EVIOCGMTSLOTS(sizeof(now)), &now) < 0 ||
          ioctl(fd, EVIOCGABS(now.code), &range) < 0)
        continue;
      const int value = now.values[at];
      events[n++] = (struct input_event){
          .type = EV_ABS,
          .code = (uint16_t)now.code,
          .value = value > range.maximum / 2 ? 0 : range.maximum};
      events[n++] = (struct input_event){
          .type = EV_ABS, .code = (uint16_t)now.code, .value = value};
    }
    /* A report for each: the kernel cuts one that is too long in two. */
    events[n++] = (struct input_event){.type = EV_SYN, .code = SYN_REPORT};
    ok = write(fd, events, n * sizeof(events[0])) > 0;
  }
  if (!ok)
    perror("Android was not told which fingers are lifted");
  if (fd >= 0)
    close(fd);
}

/* The same for a pen: one that tapped `zygone show`'s tile was over the glass
 * when it was taken, and would be there for Android until it is used again. All
 * in one report, so Android sees only how it ends. */
static void give_pen(int pen) {
  static const uint16_t codes[] = {BTN_TOUCH, BTN_STYLUS, BTN_STYLUS2,
                                   BTN_TOOL_RUBBER, BTN_TOOL_PEN};
  const size_t count = sizeof(codes) / sizeof(codes[0]);
  const int fd = to_write(pen);
  const struct abilities a = abilities(pen);
  struct abilities now = {0};
  bool ok = false;
  for (int i = 0; fd >= 0 && i < LIFT_MS / 10; i++) {
    ok = ioctl(fd, EVIOCGKEY(sizeof(now.key)), now.key) >= 0;
    if (!ok || !has_bit(now.key, BTN_TOUCH))
      break;
    usleep(10000);
  }
  ioctl(pen, EVIOCGRAB, 0);
  struct input_event events[2 * sizeof(codes) / sizeof(codes[0]) + 1];
  size_t n = 0;
  for (size_t i = 0; i < count; i++) {
    if (!has_bit(a.key, codes[i]))
      continue;
    const int value = has_bit(now.key, codes[i]);
    events[n++] =
        (struct input_event){.type = EV_KEY, .code = codes[i], .value = !value};
    events[n++] =
        (struct input_event){.type = EV_KEY, .code = codes[i], .value = value};
  }
  events[n++] = (struct input_event){.type = EV_SYN, .code = SYN_REPORT};
  if (!ok || write(fd, events, n * sizeof(events[0])) < 0)
    perror("Android was not told where the pen is");
  if (fd >= 0)
    close(fd);
}

void input_close(struct input *input) {
  input_give_keys(input);
  if (input->touch >= 0) {
    if (input->grabbed)
      give_touch(input->touch);
    close(input->touch);
  }
  for (int i = 0; i < input->key_count; i++)
    close(input->keys[i]);
  for (int i = 0; i < input->device_count; i++) {
    const struct abilities a = abilities(input->devices[i].fd);
    if (is_touchpad(&a)) /* Android follows its slots too */
      give_touch(input->devices[i].fd);
    else if (is_pen(&a))
      give_pen(input->devices[i].fd);
    else
      ioctl(input->devices[i].fd, EVIOCGRAB, 0);
    close(input->devices[i].fd);
  }
  if (input->watch >= 0)
    close(input->watch);
  *input = (struct input){.touch = -1, .watch = -1};
  no_clones(input);
}

struct pressed input_pressed(struct input *input, int index) {
  struct pressed pressed = {0};
  struct input_event events[16];
  const int clone = input->clones[index];
  const ssize_t size = read(input->keys[index], events, sizeof(events));
  if (size == 0 || (size < 0 && errno != EAGAIN && errno != EINTR)) {
    /* Unplugged: a headset and a USB keyboard have volume keys too. poll()
     * would tell of it without an end, and passes over -1. Gone, the copy has
     * the kernel lift what it held, and nobody holds Volume Down on it. */
    if (clone >= 0)
      close(clone);
    close(input->keys[index]);
    input->keys[index] = input->clones[index] = -1;
    pressed.volume_down_released = true;
  }
  for (size_t i = 0; size > 0 && i < (size_t)size / sizeof(events[0]); i++) {
    const bool volume =
        events[i].type == EV_KEY &&
        (events[i].code == KEY_VOLUMEUP || events[i].code == KEY_VOLUMEDOWN);
    if (clone >= 0 && !volume &&
        write(clone, &events[i], sizeof(events[i])) < 0) {
      /* a full copy loses that key, as a busy device would */
    }
    if (events[i].type != EV_KEY)
      continue;
    const bool press = events[i].value == 1;
    pressed.volume_up |= press && events[i].code == KEY_VOLUMEUP;
    if (press && events[i].code == KEY_VOLUMEDOWN) {
      pressed.volume_down = true;
      pressed.volume_down_released = false; /* down again, and maybe held */
    }
    pressed.volume_down_released |=
        events[i].value == 0 && events[i].code == KEY_VOLUMEDOWN;
    pressed.power |= press && events[i].code == KEY_POWER;
  }
  return pressed;
}
