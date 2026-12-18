/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */

/* floor.c against a made-up /sys: it holds the GPU at the top and gives back
 * exactly what was there. */
#include "zygone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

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

  const char *kgsl = "/sys/class/kgsl/kgsl-3d0/min_clock_mhz";
  fresh();
  put(kgsl, "305\n");
  put("/sys/class/kgsl/kgsl-3d0/max_clock_mhz", "1100\n");
  floor_hold(root);
  expect(kgsl, "1100", "Qualcomm held");
  floor_release(root);
  expect(kgsl, "305", "Qualcomm released");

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
