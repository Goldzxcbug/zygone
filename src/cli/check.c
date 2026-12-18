/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Tells whether this phone can do it. Reads only, changes nothing. */
#include "zygone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool all_ok = true;

static void line(bool ok, const char *name, const char *value) {
  printf("%s  %-12s %s\n", ok ? "ok  " : "FAIL", name, value);
  all_ok = all_ok && ok;
}

static void info(const char *name, const char *value) {
  printf("      %-12s %s\n", name, value);
}

static void property(char *out, size_t size, const char *name) {
  if (RUN(out, size, "getprop", name) != 0)
    out[0] = '\0';
}

int check(void) {
  char text[256], sdk[16], out[4096];
  struct screen_info screen;
  struct input input;

  property(text, sizeof(text), "ro.product.model");
  info("phone", text);
  property(sdk, sizeof(sdk), "ro.build.version.sdk");
  property(out, sizeof(out), "ro.build.version.release");
  snprintf(text, sizeof(text), "%.32s (API %.8s), 10 or newer", out, sdk);
  line(atoi(sdk) >= 29, "Android", text);
  line(RUN(out, sizeof(out), "pidof", "surfaceflinger") == 0, "display",
       "SurfaceFlinger runs");
  if (screen_read(&screen)) {
    snprintf(text, sizeof(text), "%dx%d at %d Hz", screen.width, screen.height,
             screen.hz);
    line(true, "screen", text);
  } else {
    line(false, "screen", "size unknown");
  }
  if (input_open(&input, false)) {
    snprintf(text, sizeof(text), "up to %d,%d, with %d button device(s)",
             input.max_x, input.max_y, input.key_count);
    line(true, "touch", text);
    input_close(&input);
  } else {
    line(false, "touch", "no touchscreen, or no Volume Down key");
  }
  line(access("/system/bin/app_process", X_OK) == 0, "app_process",
       "/system/bin/app_process");

  info("kernel side", access("/dev/dri/card0", F_OK) == 0      ? "DRM"
                      : access("/dev/graphics/fb0", F_OK) == 0 ? "framebuffer"
                                                               : "unknown");
  const bool lights = RUN(out, sizeof(out), "service", "check",
                          "android.hardware.light.ILights/default") == 0 &&
                      strstr(out, ": found");
  info("backlight",
       lights ? "lights HAL (AIDL)"
              : "SurfaceFlinger or lights HAL (HIDL), not tested yet");
  const char *floor = floor_found("");
  info("GPU floor", floor ? floor : "none known here, only the touch boost");
  info("Droidspaces",
       access("/data/local/Droidspaces/bin/droidspaces", X_OK) == 0
           ? "installed"
           : "not found");
  return all_ok ? 0 : 1;
}
