/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Clawd on his own, to test a screen without the rest of Zygone. usage: clawd
 * SOCKET SECONDS [WAITING_FOR] */
#include "../src/clawd/clawd.h"

#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
  if (argc != 3 && argc != 4) {
    fprintf(stderr, "usage: %s SOCKET SECONDS [WAITING_FOR]\n", argv[0]);
    return 2;
  }
  return clawd_run(argv[1], atoi(argv[2]), argc == 4 ? argv[3] : NULL);
}
