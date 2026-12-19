/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The touchscreen as a laptop's touchpad, for desktops whose buttons are too
 * small for a finger. One finger moves the mouse, a tap clicks, two fingers
 * scroll or click the right button, and a touch right after a tap holds the
 * left one. Three fingers tap to go to plain touch and back.
 *
 * As libinput does it, a tap presses the left button at once and lets it go a
 * moment later, so that a touch in that moment keeps it down: a drag is then
 * one press, never a press, a release and a press, which a desktop takes for a
 * double-click, and Plasma maximizes a window dragged by its title. */
#include "internal.h"

#include <linux/input-event-codes.h>
#include <math.h>

#define TAP_MS 200 /* shorter than this, and in its place, a touch is a tap */
#define AGAIN_MS                                                               \
  180              /* a touch this soon after a tap holds the button:          \
                      libinput's tap timeout */
#define SLIDE_MM 2 /* as far as a tap may slide */
#define SCROLL 0.5 /* of the wheel's unit for a pixel under the fingers */

static void click(struct server *server, uint32_t button) {
  pointer_button(server, button, true);
  pointer_frame(server);
  pointer_button(server, button, false);
}

/* The tap's release, when no touch came to hold the button. */
static void let_go(struct server *server) {
  struct pad *pad = &server->pad;
  if (pad->release)
    wl_event_source_timer_update(pad->release, 0);
  if (!pad->held)
    return;
  pad->held = false;
  pointer_button(server, BTN_LEFT, false);
  pointer_frame(server);
}

static int waited(void *data) {
  let_go(data);
  return 0;
}

void touchpad_destroy(struct server *server) {
  if (server->pad.release)
    wl_event_source_remove(server->pad.release);
  server->pad.release = NULL;
}

void touchpad_packet(struct server *server, int fingers, double dx, double dy) {
  struct pad *pad = &server->pad;
  const int64_t now = now_ms();
  if (fingers > 0 && pad->most == 0) { /* a touch begins */
    pad->began_ms = now;
    pad->slid = 0;
    if (pad->held && fingers == 1 && now - pad->tapped_ms < AGAIN_MS) {
      wl_event_source_timer_update(pad->release, 0);
      pad->held = false; /* still pressed: now a drag's */
      pad->dragging = true;
    } else {
      let_go(server);
    }
  }
  if (fingers > pad->most)
    pad->most = fingers;
  pad->slid += fabs(dx) + fabs(dy);
  if (pad->on && fingers > 0 && (dx != 0 || dy != 0)) {
    if (pad->most == 1) {
      pointer_motion(server, dx * server->pointer.speed,
                     dy * server->pointer.speed);
    } else if (pad->most == 2 && fingers == 2) {
      /* What is under the fingers goes with them. */
      pointer_scroll(server, -dx * SCROLL, -dy * SCROLL);
      pad->scrolling = true;
    }
    pointer_frame(server);
  }
  if (fingers > 0 || pad->most == 0)
    return;

  const int most = pad->most;
  const bool tap =
      now - pad->began_ms < TAP_MS &&
      pad->slid * server->panel->width_mm < SLIDE_MM * server->panel->width;
  pad->most = 0;
  if (tap && most == 3) {
    server_touchpad(server, !pad->on);
    return;
  }
  if (!pad->on)
    return;
  if (pad->dragging) {
    pointer_button(server, BTN_LEFT, false);
    pad->dragging = false;
    if (tap && most == 1) { /* a second tap, not a drag: a double-click */
      pointer_frame(server);
      click(server, BTN_LEFT);
    }
  } else if (tap && most == 1) {
    if (!pad->release)
      pad->release = wl_event_loop_add_timer(server->loop, waited, server);
    pointer_button(server, BTN_LEFT, true);
    pad->held = true;
    pad->tapped_ms = now;
    if (pad->release)
      wl_event_source_timer_update(pad->release, AGAIN_MS);
    else
      let_go(server); /* no timer: a click at once, as before */
  } else if (tap && most == 2) {
    click(server, BTN_RIGHT);
  }
  if (pad->scrolling)
    pointer_scroll(server, 0, 0);
  pad->scrolling = false;
  pointer_frame(server);
}
