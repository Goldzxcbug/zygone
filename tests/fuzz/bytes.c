/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Whatever bytes and files into a client's socket, after it has bound every
 * global: 8 bytes for the world, then pieces of 12 bits of length, 4 that say
 * which file goes with it, and that many bytes. */
#define STEP_BYTES 0
#include "wayland.c"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < WORLD_BYTES)
    return -1;
  (void)step;
  begin(data);
  struct client *c = &clients[0];
  world_device(DEVICE_MICE, data); /* so there is a wl_pointer to ask for */
  arrive(c, 0);
  for (size_t at = WORLD_BYTES; at + 2 < size && !world.stopped;) {
    size_t length = (data[at + 1] & 15u) << 8 | data[at];
    const int kind = data[at + 1] >> 4, fd = kind ? any_file(c, kind) : -1;
    at += 2;
    if (length > size - at)
      length = size - at;
    send_bytes(c, &data[at], length, &fd, fd >= 0);
    at += length;
    turn();
    world_vsync();
    world_release();
  }
  end();
  return 0;
}
