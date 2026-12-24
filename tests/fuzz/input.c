/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Any events from any evdev device, of any shape, while a window takes them
 * all: 8 bytes for the world, then steps of 8 bytes. */
#define STEP_BYTES 8
#include "wayland.c"

#include "steps.h"

/* What this step's device says when it is well. */
static const int codes[][2] = {{EV_ABS, ABS_MT_SLOT},
                               {EV_ABS, ABS_MT_TRACKING_ID},
                               {EV_ABS, ABS_MT_POSITION_X},
                               {EV_ABS, ABS_MT_POSITION_Y},
                               {EV_ABS, ABS_MT_PRESSURE},
                               {EV_SYN, SYN_REPORT},
                               {EV_SYN, SYN_DROPPED},
                               {EV_KEY, BTN_LEFT},
                               {EV_KEY, BTN_RIGHT},
                               {EV_KEY, BTN_MIDDLE},
                               {EV_ABS, ABS_X},
                               {EV_ABS, ABS_Y},
                               {EV_KEY, BTN_TOOL_PEN},
                               {EV_KEY, BTN_TOOL_RUBBER},
                               {EV_KEY, BTN_TOUCH},
                               {EV_KEY, BTN_STYLUS},
                               {EV_KEY, BTN_STYLUS2},
                               {EV_REL, REL_X},
                               {EV_REL, REL_Y},
                               {EV_REL, REL_WHEEL},
                               {EV_REL, REL_HWHEEL},
                               {EV_KEY, KEY_CAPSLOCK},
                               {EV_KEY, KEY_LEFTSHIFT},
                               {EV_KEY, KEY_A}};
#define CODES (int)(sizeof(codes) / sizeof(codes[0]))

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < WORLD_BYTES)
    return -1;
  begin(data);
  struct client *c = &clients[0];
  world_ask(CONTROL_SHOW, data[7] >> 5 & 2); /* with pressure, or not */
  world_device(DEVICE_MICE, data);
  arrive(c, 0);
  inputs(c);
  step((const uint8_t[12]){0x60 + WINDOW}, data);
  for (size_t at = WORLD_BYTES; at + STEP_BYTES <= size && !world.stopped;
       at += STEP_BYTES) {
    const uint8_t *s = &data[at];
    int32_t value;
    memcpy(&value, &s[4], sizeof(value));
    const int to[] = {world.touch, world.devices[0], world.devices[1],
                      world.devices[2], world.devices[3]};
    if (s[0] < 200) {
      const bool any = s[1] >= 0xf0;
      const int event[1][3] = {
          {any ? s[2] % 6 : codes[s[1] % CODES][0],
           any ? s[2] << 8 | s[3]
               : codes[s[1] % CODES][1] + s[3] % 2 * (s[2] / 32),
           value}};
      world_events(to[s[0] % 5], event, 1);
    } else if (s[0] < 215) {
      shim_later(s[1]);
    } else if (s[0] < 225) {
      world_device(s[1] % 4, &s[2]);
    } else if (s[0] < 245) {
      const uint8_t zygone[12] = {0x60 + ZYGONE, 0, s[1], s[2]};
      step(zygone, data);
    } else {
      world_vsync();
    }
    if (!(s[0] & 1) || s[0] >= 200)
      turn();
  }
  end();
  return 0;
}
