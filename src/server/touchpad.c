/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Touchpads: the touchscreen as one, for desktops whose buttons are too small
 * for a finger, and real ones. docs/INPUT.md has the gestures.
 *
 * It behaves as libinput does with its defaults, and its states, times and
 * distances are from src/evdev-mt-touchpad-tap.c and
 * src/evdev-mt-touchpad-gestures.c there, less palms and thumbs at rest. But a
 * clickpad's button goes by the number of fingers, which is libinput's other
 * way: no corner of it has to be found blind. A page follows the fingers, which
 * is its other way too. The drag that goes on at an edge and the tap of four
 * are ours. Their notice:
 *
 * Copyright (c) 2013-2015 Red Hat, Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice (including the next
 * paragraph) shall be included in all copies or substantial portions of the
 * Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
 * FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
 * DEALINGS IN THE SOFTWARE.
 */
#include "internal.h"

#include <linux/input-event-codes.h>
#include <math.h>
#include <poll.h>

#define TAP_MS 180 /* a tap's touch, at most */
/* From a tap to the touch that drags. */
#define AGAIN_MS(fingers) (160 + 20 * (fingers))
#define EDGE_MS 300 /* for a drag that ran out of glass to go on */
#define EDGE_MM 5
#define FOUR_MS 300  /* a tap of four, from the first to land to the last */
#define SLIDE_MM 1.3 /* as far as a finger may slide in a tap */

#define QUICK_HOLD_MS 40 /* one or two fingers, to stop a rolling page */
#define HOLD_MS 180
#define COUNT_MS 100 /* fingers never land or lift all at once */
#define SIDE_MS 150  /* two fingers side by side scroll from here on */
#define PINCH_MS 300 /* until then a scroll may turn out to be a pinch */
#define STILL_MM 0.5
#define PINCH_MM 1.5
#define SCROLL 0.5 /* of the wheel's unit for a pixel under the fingers */

static double mm(const struct pad *pad, double pixels) {
  return pixels * pad->server->panel->width_mm / pad->server->panel->width;
}

/* How far a finger is from where it landed. */
static bool slid(const struct pad *pad, const struct pad_finger *finger) {
  return mm(pad, hypot(finger->x - finger->tap_x, finger->y - finger->tap_y)) >
         SLIDE_MM;
}

/* Taps, and drags that begin with one.
 *
 * A tap presses its button at once and lets it go a moment later, so that a
 * touch in that moment keeps it down: a drag is then one press, never a press,
 * a release and a press, which a desktop takes for a double-click, and Plasma
 * maximizes a window dragged by its title. */

enum event { LANDS, LIFTS, SLIDES, TIME };

/* Where each event leads from each state. None given: it changes nothing. */
static const struct step {
  enum tap next;
  int ms; /* until TIME, 0 for never */
  enum { NOTHING, LET_GO, LEFT, RIGHT, MIDDLE, CLICK_MIDDLE } act;
} steps[TAP_STATES][4] = {
    [TAP_IDLE] = {[LANDS] = {TAP_ONE, TAP_MS, NOTHING}},
    [TAP_ONE] = {[LANDS] = {TAP_TWO, TAP_MS, NOTHING},
                 [LIFTS] = {TAP_TAPPED, AGAIN_MS(1), LEFT},
                 [SLIDES] = {TAP_DEAD, 0, NOTHING},
                 [TIME] = {TAP_ONE_HELD, 0, NOTHING}},
    [TAP_ONE_HELD] = {[LANDS] = {TAP_TWO, TAP_MS, NOTHING},
                      [LIFTS] = {TAP_IDLE, 0, NOTHING},
                      [SLIDES] = {TAP_DEAD, 0, NOTHING}},
    [TAP_TWO] = {[LANDS] = {TAP_THREE, TAP_MS, NOTHING},
                 [LIFTS] = {TAP_TWO_LESS_ONE, TAP_MS, NOTHING},
                 [SLIDES] = {TAP_DEAD, 0, NOTHING},
                 [TIME] = {TAP_TWO_HELD, 0, NOTHING}},
    [TAP_TWO_HELD] = {[LANDS] = {TAP_THREE, TAP_MS, NOTHING},
                      [LIFTS] = {TAP_ONE_HELD, 0, NOTHING},
                      [SLIDES] = {TAP_DEAD, 0, NOTHING}},
    [TAP_TWO_LESS_ONE] = {[LANDS] = {TAP_TWO_HELD, 0, NOTHING},
                          [LIFTS] = {TAP_TAPPED, AGAIN_MS(2), RIGHT},
                          [SLIDES] = {TAP_DEAD, 0, NOTHING},
                          [TIME] = {TAP_ONE_HELD, 0, NOTHING}},
    [TAP_THREE] = {[LANDS] = {TAP_DEAD, 0, NOTHING},
                   [LIFTS] = {TAP_THREE_LESS_ONE, TAP_MS, NOTHING},
                   [SLIDES] = {TAP_DEAD, 0, NOTHING},
                   [TIME] = {TAP_THREE_HELD, 0, NOTHING}},
    [TAP_THREE_HELD] = {[LANDS] = {TAP_DEAD, 0, NOTHING},
                        [LIFTS] = {TAP_TWO_HELD, 0, NOTHING},
                        [SLIDES] = {TAP_DEAD, 0, NOTHING}},
    /* One of three lifted in time is enough for a click. */
    [TAP_THREE_LESS_ONE] = {[LANDS] = {TAP_THREE, TAP_MS, CLICK_MIDDLE},
                            [LIFTS] = {TAP_THREE_LESS_TWO, TAP_MS, NOTHING},
                            [SLIDES] = {TAP_DEAD, 0, CLICK_MIDDLE},
                            [TIME] = {TAP_TWO_HELD, 0, CLICK_MIDDLE}},
    [TAP_THREE_LESS_TWO] = {[LANDS] = {TAP_TWO, TAP_MS, CLICK_MIDDLE},
                            [LIFTS] = {TAP_TAPPED, AGAIN_MS(3), MIDDLE},
                            [SLIDES] = {TAP_DEAD, 0, CLICK_MIDDLE},
                            [TIME] = {TAP_ONE_HELD, 0, CLICK_MIDDLE}},
    [TAP_TAPPED] = {[LANDS] = {TAP_DRAG_OR_TAP, TAP_MS, NOTHING},
                    [TIME] = {TAP_IDLE, 0, LET_GO}},
    /* Lifted at once it was a second tap: a double-click. */
    [TAP_DRAG_OR_TAP] = {[LANDS] = {TAP_TWO, TAP_MS, LET_GO},
                         [LIFTS] = {TAP_TAPPED, AGAIN_MS(1), LEFT},
                         [SLIDES] = {TAP_DRAG, 0, NOTHING},
                         [TIME] = {TAP_DRAG, 0, NOTHING}},
    [TAP_DRAG] = {[LANDS] = {TAP_DRAG_TWO, 0, NOTHING},
                  [LIFTS] = {TAP_IDLE, 0, LET_GO}},    /* but see tap_event() */
    [TAP_DRAG_TWO] = {[LANDS] = {TAP_DEAD, 0, LET_GO}, /* a third finger */
                      [LIFTS] = {TAP_DRAG, 0, NOTHING}},
    [TAP_DRAG_PAUSED] = {[LANDS] = {TAP_DRAG_AGAIN, TAP_MS, NOTHING},
                         [TIME] = {TAP_IDLE, 0, LET_GO}},
    [TAP_DRAG_AGAIN] = {[LANDS] = {TAP_DEAD, 0, LET_GO},
                        [LIFTS] = {TAP_IDLE, 0, LET_GO},
                        [SLIDES] = {TAP_DRAG, 0, NOTHING},
                        [TIME] = {TAP_DRAG, 0, NOTHING}},
    /* TAP_DEAD: until the last finger lifts, see tap_event(). */
};

static void let_go(struct pad *pad) {
  if (!pad->button)
    return;
  pointer_button(pad->server, pad->button, false);
  pointer_frame(pad->server);
  pad->button = 0;
}

static void press(struct pad *pad, uint32_t button) {
  let_go(pad);
  pad->button = button;
  pointer_button(pad->server, button, true);
  pointer_frame(pad->server);
}

static bool at_edge(const struct pad *pad, const struct pad_finger *finger) {
  const struct panel *panel = pad->server->panel;
  const double width = pad->width > 0 ? pad->width : panel->width,
               height = pad->height > 0 ? pad->height : panel->height;
  return mm(pad, fmin(fmin(finger->x, width - finger->x),
                      fmin(finger->y, height - finger->y))) < EDGE_MM;
}

static void tap_event(struct pad *pad, enum event event,
                      const struct pad_finger *finger) {
  struct step step = steps[pad->tap][event];
  if (pad->tap == TAP_DRAG && event == LIFTS && at_edge(pad, finger))
    step = (struct step){TAP_DRAG_PAUSED, EDGE_MS, NOTHING};
  if (pad->tap == TAP_DEAD && event == LIFTS && pad->touching == 0)
    step.next = TAP_IDLE;
  if (step.next == TAP_SAME)
    return;
  pad->tap = step.next;
  wl_event_source_timer_update(pad->tap_timer, step.ms);
  switch (step.act) {
  case NOTHING:
    break;
  case LET_GO:
    let_go(pad);
    break;
  case LEFT:
    press(pad, BTN_LEFT);
    break;
  case RIGHT:
    press(pad, BTN_RIGHT);
    break;
  case MIDDLE:
    press(pad, BTN_MIDDLE);
    break;
  case CLICK_MIDDLE:
    press(pad, BTN_MIDDLE);
    let_go(pad);
    break;
  }
}

static int tap_time(void *data) {
  struct pad *pad = data;
  /* libwayland runs timers first. After a picture that took long to copy, the
   * lift that makes this a tap may have come in time, and still wait. */
  struct pollfd came = {.fd = pad->fd, .events = POLLIN};
  if (poll(&came, 1, 0) > 0 && came.revents & POLLIN)
    wl_event_source_timer_update(pad->tap_timer, 1);
  else
    tap_event(pad, TIME, NULL);
  return 0;
}

static bool dragging(const struct pad *pad) {
  return pad->tap == TAP_DRAG || pad->tap == TAP_DRAG_TWO ||
         pad->tap == TAP_DRAG_PAUSED || pad->tap == TAP_DRAG_AGAIN;
}

/* Whether a tap may still come of it: the fingers move nothing yet. */
static bool undecided(const struct pad *pad) {
  return pad->tap == TAP_ONE || pad->tap == TAP_TWO || pad->tap == TAP_THREE ||
         pad->tap == TAP_DRAG_OR_TAP || pad->tap == TAP_DRAG_AGAIN;
}

/* What moving fingers do: the mouse, a scroll, a swipe or a pinch. Two of them
 * tell, the top one and the bottom one, whose distance is a pinch's. */

static double moved(const struct pad *pad, const struct pad_finger *finger) {
  return mm(pad, hypot(finger->x - finger->from_x, finger->y - finger->from_y));
}

/* More than a quarter turn between the ways the two went. */
static bool apart(const struct pad *pad) {
  const struct pad_finger *a = pad->first, *b = pad->second;
  return (a->x - a->from_x) * (b->x - b->from_x) +
             (a->y - a->from_y) * (b->y - b->from_y) <
         0;
}

static void motion_end(struct pad *pad, bool cancelled) {
  const enum motion was = pad->motion;
  pad->motion = MOTION_NONE;
  wl_event_source_timer_update(pad->hold_timer, 0);
  if (was == MOTION_SCROLL) {
    pointer_scroll(pad->server, 0, 0);
    pointer_frame(pad->server);
  } else if (was == MOTION_HOLD || was == MOTION_SWIPE || was == MOTION_PINCH) {
    gestures_end(pad, cancelled);
  }
}

static void pick_two(struct pad *pad) {
  pad->first = pad->second = NULL;
  for (int i = 0; i < MAX_FINGERS; i++) {
    struct pad_finger *finger = &pad->fingers[i];
    if (!finger->down)
      continue;
    finger->from_x = finger->x;
    finger->from_y = finger->y;
    if (!pad->first || finger->y < pad->first->y)
      pad->first = finger;
    if (!pad->second || finger->y >= pad->second->y)
      pad->second = finger;
  }
}

static void motion_look(struct pad *pad) {
  pick_two(pad);
  pad->motion = MOTION_UNKNOWN;
  pad->began_ms = now_ms();
  wl_event_source_timer_update(pad->hold_timer,
                               pad->count <= 2 ? QUICK_HOLD_MS : HOLD_MS);
}

static int hold_time(void *data) {
  struct pad *pad = data;
  if (pad->motion == MOTION_UNKNOWN && !dragging(pad) &&
      pad->tap != TAP_DRAG_OR_TAP) {
    pad->motion = MOTION_HOLD;
    gestures_begin(pad, GESTURE_HOLD, pad->count);
  }
  return 0;
}

/* What the two fingers look like by now, MOTION_UNKNOWN if nothing yet. */
static enum motion motion_guess(const struct pad *pad) {
  const struct pad_finger *a = pad->first, *b = pad->second;
  const double less = fmin(moved(pad, a), moved(pad, b)),
               more = fmax(moved(pad, a), moved(pad, b));
  /* With more fingers there is more to go wrong. */
  const int extra = pad->count - 2;
  const double least = 1.5 + 0.5 * extra, most = 4 + 2.0 * extra;
  const enum motion together = extra ? MOTION_SWIPE : MOTION_SCROLL;
  if (more < 1)
    return MOTION_UNKNOWN;
  if (now_ms() - pad->began_ms > SIDE_MS && mm(pad, fabs(a->x - b->x)) < 40 &&
      mm(pad, fabs(a->y - b->y)) < 7)
    return together;
  if (less < least) /* one moves and the other rests: a scroll, or a thumb */
    return more < most ? MOTION_UNKNOWN : extra ? MOTION_PINCH : MOTION_SCROLL;
  return apart(pad) ? MOTION_PINCH : together;
}

/* How far apart the two fingers are, which way, and the point between them. */
static struct pinch pinch_now(const struct pad *pad) {
  const struct pad_finger *a = pad->first, *b = pad->second;
  return (struct pinch){.distance = hypot(a->x - b->x, a->y - b->y),
                        .angle = atan2(a->y - b->y, a->x - b->x) * 180 / M_PI,
                        .x = (a->x + b->x) / 2,
                        .y = (a->y + b->y) / 2};
}

static void motion_begin(struct pad *pad, enum motion motion) {
  motion_end(pad, true);
  pad->motion = motion;
  if (motion == MOTION_SCROLL)
    pad->scroll = (struct scroll){0};
  if (motion == MOTION_SWIPE)
    gestures_begin(pad, GESTURE_SWIPE, pad->count);
  if (motion == MOTION_PINCH) {
    pad->pinch = pinch_now(pad);
    pad->pinch.began = fmax(pad->pinch.distance, 1);
    gestures_begin(pad, GESTURE_PINCH, pad->count);
  }
}

/* A scroll is never quite straight. It stays on the axis it keeps to for 100
 * ms, and goes free for good once it is clearly meant to be diagonal. Slopes:
 * 3.73 is 75 degrees, 1.73 is 60, 0.57 is 30 and 0.27 is 15. */
static void keep_straight(struct pad *pad, double *dx, double *dy) {
  struct scroll *scroll = &pad->scroll;
  if (scroll->across && scroll->along)
    return;
  const int64_t now = now_ms();
  const int since = scroll->last_ms && now - scroll->last_ms <= 100
                        ? (int)(now - scroll->last_ms)
                        : 0;
  scroll->last_ms = now;
  /* Where it went before counts less and less. */
  const double fade = since == 0    ? 0
                      : since <= 33 ? (50.0 - since) / 50
                                    : (100.0 - since) / 200;
  scroll->x = scroll->x * fade + mm(pad, *dx);
  scroll->y = scroll->y * fade + mm(pad, *dy);
  const double length = hypot(scroll->x, scroll->y),
               slope = scroll->x != 0 ? fabs(scroll->y / scroll->x) : INFINITY;
  if (length > 0.15 && slope >= 0.57) {
    scroll->along_ms = (int)fmin(scroll->along_ms + since, 100);
    if (slope >= 3.73)
      scroll->across_ms = (int)fmax(scroll->across_ms - since, 0);
  }
  if (length > 0.15 && slope < 1.73) {
    scroll->across_ms = (int)fmin(scroll->across_ms + since, 100);
    if (slope < 0.27)
      scroll->along_ms = (int)fmax(scroll->along_ms - since, 0);
  }
  if (scroll->across_ms == 100) {
    scroll->across = true;
    scroll->along = scroll->along && scroll->along_ms >= 50;
  }
  if (scroll->along_ms == 100) {
    scroll->along = true;
    scroll->across = scroll->across && scroll->across_ms >= 50;
  }
  if (length > 5 && slope >= 0.57 && slope < 1.73)
    scroll->across = scroll->along = true;
  if (scroll->across != scroll->along) {
    *(scroll->along ? dx : dy) = 0;
  } else if (!scroll->across) { /* not known yet */
    if (slope >= 1.73)
      *dx = 0;
    if (slope < 0.57)
      *dy = 0;
  }
}

/* dx and dy: how far the fingers went in this packet, on average. */
static void motion_step(struct pad *pad, double dx, double dy) {
  const double speed = pad->server->pointer.speed;
  if (pad->motion == MOTION_NONE)
    motion_look(pad);
  if (undecided(pad) || (dx == 0 && dy == 0 && pad->count == 1))
    return;
  if (pad->count == 1) {
    /* A finger that hardly moves goes on holding, and moves the mouse. */
    if (pad->motion != MOTION_MOUSE && moved(pad, pad->first) >= STILL_MM)
      motion_begin(pad, MOTION_MOUSE);
    pointer_motion(pad->server, dx * speed, dy * speed);
    pointer_frame(pad->server);
    return;
  }
  if (pad->motion == MOTION_UNKNOWN || pad->motion == MOTION_HOLD) {
    const enum motion motion = motion_guess(pad);
    if (motion == MOTION_UNKNOWN)
      return;
    motion_begin(pad, motion);
  }
  if (pad->motion == MOTION_SCROLL && now_ms() - pad->began_ms < PINCH_MS &&
      apart(pad) && moved(pad, pad->first) >= PINCH_MM &&
      moved(pad, pad->second) >= PINCH_MM)
    motion_begin(pad, MOTION_PINCH);

  if (pad->motion == MOTION_SCROLL) {
    keep_straight(pad, &dx, &dy);
    if (dx == 0 && dy == 0) /* which would say that the scroll ended */
      return;
    /* What is under the fingers goes with them. */
    pointer_scroll(pad->server, -dx * SCROLL, -dy * SCROLL);
    pointer_frame(pad->server);
  } else if (pad->motion == MOTION_SWIPE && (dx != 0 || dy != 0)) {
    gestures_update(pad, dx * speed, dy * speed, 1, 0);
  } else if (pad->motion == MOTION_PINCH) {
    const struct pinch was = pad->pinch, now = pinch_now(pad);
    if (now.x == was.x && now.y == was.y && now.distance == was.distance &&
        now.angle == was.angle)
      return;
    pad->pinch = now;
    pad->pinch.began = was.began;
    gestures_update(pad, (now.x - was.x) * speed, (now.y - was.y) * speed,
                    now.distance / was.began,
                    remainder(now.angle - was.angle, 360));
  }
}

/* A finger that moves the mouse and a thumb that presses are further apart than
 * two fingers of a click: libinput's 40 mm, and the 20 from top to bottom below
 * which it asks nothing more. */
static bool side_by_side(struct pad *pad) {
  pick_two(pad);
  const struct pad_finger *a = pad->first, *b = pad->second;
  return mm(pad, fabs(a->x - b->x)) <= 40 && mm(pad, fabs(a->y - b->y)) <= 20;
}

/* The buttons to press down. True while one is: nothing is a tap then. */
static bool clicks(struct pad *pad, int down) {
  const bool held = pad->keys[0] || pad->keys[1] || pad->keys[2];
  if (held) {
    let_go(pad);
    wl_event_source_timer_update(pad->tap_timer, 0);
    pad->tap = down > 0 ? TAP_DEAD : TAP_IDLE;
    pad->touching = down;
  }
  for (int i = 0; i < 3; i++) {
    if (pad->keys[i] == (pad->clicks[i] != 0))
      continue;
    uint32_t button = pad->clicks[i]; /* the fingers may be others by now */
    if (pad->keys[i])
      button = !pad->clickpad || i > 0          ? BTN_LEFT + (uint32_t)i
               : down > 2                       ? BTN_MIDDLE
               : down == 2 && side_by_side(pad) ? BTN_RIGHT
                                                : BTN_LEFT;
    pad->clicks[i] = pad->keys[i] ? button : 0;
    pointer_button(pad->server, button, pad->keys[i]);
    pointer_frame(pad->server);
  }
  return held;
}

/* The fingers that count, when they stayed as many as they are for a while. */
static int count_time(void *data) {
  struct pad *pad = data;
  if (!pad->next_count)
    return 0;
  motion_end(pad, true);
  pad->count = pad->next_count;
  pad->next_count = 0;
  if (pad->count <= 4) /* a resting finger sends no packet to look at */
    motion_look(pad);
  return 0;
}

static void count(struct pad *pad, int down, bool changed) {
  if (down == pad->count) {
    pad->next_count = 0;
    if (changed && down > 0) { /* one lifted and landed somewhere else */
      pick_two(pad);
      if (pad->motion == MOTION_PINCH) { /* libinput lets its size jump */
        const double scale = fmax(pad->pinch.distance, 1) / pad->pinch.began;
        pad->pinch = pinch_now(pad);
        pad->pinch.began = fmax(pad->pinch.distance, 1) / scale;
      }
    }
  } else if (down == 0) {
    motion_end(pad, false);
    pad->count = pad->next_count = 0;
  } else if (pad->motion == MOTION_NONE || pad->motion == MOTION_UNKNOWN ||
             pad->motion == MOTION_MOUSE) {
    motion_end(pad, true);
    pad->count = down;
    pad->next_count = 0;
  } else if (down != pad->next_count) {
    pad->next_count = down;
    wl_event_source_timer_update(pad->count_timer, COUNT_MS);
  }
}

/* Four fingers tap to go to plain touch and back, so in plain touch too.
 * libinput leaves that tap free. */
static bool four_tapped(struct pad *pad, int down) {
  if (pad->most == 0) {
    pad->no_tap = false;
    pad->most_ms = now_ms();
  }
  for (int i = 0; i < MAX_FINGERS; i++)
    if (pad->fingers[i].down && slid(pad, &pad->fingers[i]))
      pad->no_tap = true;
  if (down > pad->most)
    pad->most = down;
  if (down > 0)
    return false;
  const bool tapped =
      pad->most == 4 && !pad->no_tap && now_ms() - pad->most_ms < FOUR_MS;
  pad->most = 0;
  return tapped;
}

void touchpad_finger(struct pad *pad, int slot, bool down, double x, double y) {
  struct pad_finger *finger = &pad->fingers[slot];
  finger->landed = down && !finger->down;
  finger->lifted = !down && finger->down;
  finger->dx = down && finger->down ? x - finger->x : 0;
  finger->dy = down && finger->down ? y - finger->y : 0;
  finger->down = down;
  finger->x = x;
  finger->y = y;
  if (finger->landed) {
    finger->tap_x = x;
    finger->tap_y = y;
  }
}

void touchpad_packet(struct pad *pad) {
  int down = 0;
  const struct pad_finger *most = &pad->fingers[0]; /* that moved the most */
  bool changed = false;
  double dx = 0, dy = 0;
  for (int i = 0; i < MAX_FINGERS; i++) {
    const struct pad_finger *finger = &pad->fingers[i];
    down += finger->down;
    changed |= finger->landed || finger->lifted;
    if (hypot(finger->dx, finger->dy) > hypot(most->dx, most->dy))
      most = finger;
    dx += finger->dx;
    dy += finger->dy;
  }
  const bool other_way = pad == &pad->server->pad && four_tapped(pad, down);
  if (pad->on) {
    const bool held = clicks(pad, down), pressing = held && pad->clickpad;
    count(pad, down, changed);
    for (int i = 0; !held && i < MAX_FINGERS; i++) {
      const struct pad_finger *finger = &pad->fingers[i];
      if (finger->landed) {
        pad->touching++;
        tap_event(pad, LANDS, finger);
      } else if (finger->lifted) {
        pad->touching--;
        tap_event(pad, LIFTS, finger);
      } else if (finger->down && slid(pad, finger)) {
        tap_event(pad, SLIDES, finger);
      }
    }
    /* The mouse, however many fingers. */
    if ((dragging(pad) || pressing) && down > 0) {
      if (pad->motion != MOTION_MOUSE)
        motion_begin(pad, MOTION_MOUSE);
      pad->count = 1;
      pad->next_count = 0;
    }
    /* A thumb that presses is never quite still, and no reason to go half as
     * far. */
    if (down > 0 && pad->count <= 4 && !pad->next_count)
      motion_step(pad, pressing ? most->dx : dx / down,
                  pressing ? most->dy : dy / down);
  }
  for (int i = 0; i < MAX_FINGERS; i++) {
    struct pad_finger *finger = &pad->fingers[i];
    finger->landed = finger->lifted = false;
    finger->dx = finger->dy = 0;
  }
  if (other_way) /* last: it cancels what is under way here */
    server_touchpad(pad->server, !pad->on);
}

void touchpad_lift(struct pad *pad, int slot) {
  const struct pad_finger *finger = &pad->fingers[slot];
  if (!finger->down)
    return;
  touchpad_finger(pad, slot, false, finger->x, finger->y);
  touchpad_packet(pad);
}

void touchpad_cancel(struct pad *pad) {
  motion_end(pad, true);
  let_go(pad);
  pad->keys[0] = pad->keys[1] = pad->keys[2] = false;
  clicks(pad, 0);
  wl_event_source_timer_update(pad->tap_timer, 0);
  pad->tap = TAP_IDLE;
  pad->touching = pad->count = pad->next_count = pad->most = 0;
  for (int i = 0; i < MAX_FINGERS; i++)
    pad->fingers[i] = (struct pad_finger){0};
}

bool touchpad_init(struct pad *pad, struct server *server) {
  pad->server = server;
  pad->fd = -1;
  pad->tap = TAP_IDLE;
  pad->tap_timer = wl_event_loop_add_timer(server->loop, tap_time, pad);
  pad->hold_timer = wl_event_loop_add_timer(server->loop, hold_time, pad);
  pad->count_timer = wl_event_loop_add_timer(server->loop, count_time, pad);
  return pad->tap_timer && pad->hold_timer && pad->count_timer;
}

void touchpad_destroy(struct pad *pad) {
  struct wl_event_source *const timers[] = {pad->tap_timer, pad->hold_timer,
                                            pad->count_timer};
  for (int i = 0; i < 3; i++)
    if (timers[i]) /* not when touchpad_init() failed half way */
      wl_event_source_remove(timers[i]);
}
