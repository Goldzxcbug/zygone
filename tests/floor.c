/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */

/* floor.c against a made-up /sys: it holds the GPU at the top and gives back
 * exactly what was there. */
#include "zygone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static char root[64];

static void put(const char *node, const char *value) {
  char path[256];
  snprintf(path, sizeof(path), "%s%s", root, node);
  for (char *slash = strchr(path + strlen(root) + 1, '/'); slash;
       slash = strchr(slash + 1, '/')) {
    *slash = '\0';
    mkdir(path, 0755);
    *slash = '/';
  }
  FILE *file = fopen(path, "w");
  fputs(value, file);
  fclose(file);
}

static int fails;

static void expect(const char *node, const char *want, const char *when) {
  char path[256], got[32] = "";
  snprintf(path, sizeof(path), "%s%s", root, node);
  FILE *file = fopen(path, "r");
  if (file) {
    if (!fgets(got, sizeof(got), file))
      got[0] = '\0';
    fclose(file);
  }
  got[strcspn(got, "\n")] = '\0';
  if (strcmp(got, want) != 0) {
    fprintf(stderr, "%s: %s is \"%s\", not \"%s\"\n", when, node, got, want);
    fails++;
  }
}

static void fresh(void) {
  snprintf(root, sizeof(root), "/tmp/zygone-floor-XXXXXX");
  if (!mkdtemp(root)) {
    perror("mkdtemp");
    exit(1);
  }
}

int main(void) {
  const char *ged = "/sys/kernel/ged/hal/custom_boost_gpu_freq";
  fresh();
  put(ged, "42\n");
  if (!floor_found(root) || strcmp(floor_found(root), ged) != 0) {
    fprintf(stderr, "MediaTek's floor was not found\n");
    fails++;
  }
  put(ged, "0\n"); /* a boost before anything is known of the phone */
  floor_hold(root);
  put(ged, "42\n"); /* it ends */
  floor_release(root);
  expect(ged, "42", "released after a boost that came first");
  floor_hold(root);
  expect(ged, "0", "held");
  put(ged, "7\n"); /* the vendor's own boost, while we hold */
  floor_hold(root);
  expect(ged, "0", "held again");
  floor_release(root);
  expect(ged, "42", "released");
  put(ged, "30\n");
  floor_release(root); /* once more, with nothing held */
  expect(ged, "30", "released twice");

  put(ged, "0\n"); /* the vendor's boost for the same touch came first */
  floor_hold(root);
  floor_release(root);
  expect(ged, "42", "released after a boost that was there before");

  const char *kgsl = "/sys/class/kgsl/kgsl-3d0/min_clock_mhz";
  fresh();
  put(kgsl, "305\n");
  put("/sys/class/kgsl/kgsl-3d0/max_clock_mhz", "1100\n");
  floor_hold(root);
  expect(kgsl, "1100", "Qualcomm held");
  floor_release(root);
  expect(kgsl, "305", "Qualcomm released");

  fresh(); /* a daemon killed while it holds, and the next one */
  put(ged, "42\n");
  put(ZG_DIR "/x", "");
  floor_recover(root); /* a new run: nothing kept yet */
  const pid_t killed = fork();
  if (killed == 0) {
    put(ged, "0\n"); /* a boost first: what is kept then is not the phone's */
    floor_hold(root);
    floor_release(root);
    put(ged, "42\n");
    floor_hold(root);
    _exit(0); /* without a release */
  }
  waitpid(killed, NULL, 0);
  expect(ged, "0", "left held");
  floor_recover(root);
  expect(ged, "42", "given back by the next");
  put(ged, "30\n");
  floor_recover(root);
  expect(ged, "30", "given back once");
  put(ZG_DIR "/floor", "/sys/kernel/ged/hal/custom_boost_gpu_freq 42\n");
  floor_recover(root); /* a file from before a reboot: nothing is held */
  expect(ged, "30", "an old file changes nothing");

  fresh(); /* a phone without any of them */
  if (floor_found(root)) {
    fprintf(stderr, "a floor was found where there is none\n");
    fails++;
  }
  floor_hold(root);
  floor_release(root);
  expect(ged, "", "nothing made");
  return fails != 0;
}
