/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* libFuzzer changes bytes. Here it changes steps of STEP_BYTES after a head of
 * HEAD_BYTES: one that comes or goes leaves the others as they were. */
#include <stdint.h>
#include <string.h>

size_t LLVMFuzzerMutate(uint8_t *data, size_t size, size_t most);
size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size, size_t most,
                               unsigned int seed);
size_t LLVMFuzzerCustomCrossOver(const uint8_t *a, size_t a_size,
                                 const uint8_t *b, size_t b_size, uint8_t *out,
                                 size_t most, unsigned int seed);

static unsigned int next_random(unsigned int *seed) {
  *seed = *seed * 1103515245u + 12345u;
  return *seed >> 8;
}

size_t LLVMFuzzerCustomMutator(uint8_t *data, size_t size, size_t most,
                               unsigned int seed) {
  if (most < HEAD_BYTES + STEP_BYTES)
    return size;
  if (size < HEAD_BYTES) {
    memset(data + size, 0, HEAD_BYTES - size);
    size = HEAD_BYTES;
  }
  uint8_t *steps = data + HEAD_BYTES;
  size_t count = (size - HEAD_BYTES) / STEP_BYTES;
  const size_t room = (most - HEAD_BYTES) / STEP_BYTES;
  for (int again = 1 + next_random(&seed) % 3; again > 0; again--) {
    const size_t at = next_random(&seed) % (count + 1),
                 from = count ? next_random(&seed) % count : 0;
    uint8_t *here = steps + at * STEP_BYTES;
    size_t some = 1 + next_random(&seed) % 4;
    switch (next_random(&seed) % 16) {
    case 0: /* the head */
      data[next_random(&seed) % HEAD_BYTES] = (uint8_t)next_random(&seed);
      break;
    case 1:
    case 2:
    case 3: /* a new one */
      if (count == room)
        break;
      memmove(here + STEP_BYTES, here, (count++ - at) * STEP_BYTES);
      for (int i = 0; i < STEP_BYTES; i++)
        here[i] = next_random(&seed) & 1 ? 0 : (uint8_t)next_random(&seed);
      here[0] = (uint8_t)next_random(&seed);
      break;
    case 4:
    case 5: /* some of them once more, there */
      if (some > count - from)
        some = count - from;
      if (count + some > room || !some)
        break;
      uint8_t kept[4 * STEP_BYTES];
      memcpy(kept, steps + from * STEP_BYTES, some * STEP_BYTES);
      memmove(here + some * STEP_BYTES, here, (count - at) * STEP_BYTES);
      memcpy(here, kept, some * STEP_BYTES);
      count += some;
      break;
    case 6:
    case 7: /* some gone */
      if (some > count - from)
        some = count - from;
      memmove(steps + from * STEP_BYTES, steps + (from + some) * STEP_BYTES,
              (count - from - some) * STEP_BYTES);
      count -= some;
      break;
    case 8: /* two change places */
      for (int i = 0; at < count && i < STEP_BYTES; i++) {
        const uint8_t was = here[i];
        here[i] = steps[from * STEP_BYTES + (size_t)i];
        steps[from * STEP_BYTES + (size_t)i] = was;
      }
      break;
    case 9:
      if (count)
        LLVMFuzzerMutate(steps + from * STEP_BYTES, STEP_BYTES, STEP_BYTES);
      break;
    default: /* one byte of one */
      if (count)
        steps[from * STEP_BYTES + next_random(&seed) % STEP_BYTES] =
            (uint8_t)(next_random(&seed) >> next_random(&seed) % 8);
      break;
    }
  }
  return HEAD_BYTES + count * STEP_BYTES;
}

/* The first steps of one, and the last of the other. */
size_t LLVMFuzzerCustomCrossOver(const uint8_t *a, size_t a_size,
                                 const uint8_t *b, size_t b_size, uint8_t *out,
                                 size_t most, unsigned int seed) {
  if (a_size < HEAD_BYTES || b_size < HEAD_BYTES)
    return 0;
  const size_t first = (a_size - HEAD_BYTES) / STEP_BYTES,
               last = (b_size - HEAD_BYTES) / STEP_BYTES,
               take = next_random(&seed) % (first + 1),
               skip = next_random(&seed) % (last + 1),
               size = HEAD_BYTES + take * STEP_BYTES;
  size_t rest = (last - skip) * STEP_BYTES;
  if (size > most)
    return 0;
  while (size + rest > most)
    rest -= STEP_BYTES;
  memcpy(out, a, size);
  memcpy(out + size, b + HEAD_BYTES + skip * STEP_BYTES, rest);
  return size + rest;
}
