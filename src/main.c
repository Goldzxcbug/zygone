/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "control.h"
#include "zygone.h"

#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Clawd without a guest still needs a root to put the socket in. */
#define OWN_ROOT ZG_DIR "/root"

static void usage(FILE *to) {
  /* __DATE__ pads a day below 10 with a space, "Dec  3 2026": that one goes */
  fprintf(to,
          "Zygone v" ZG_VERSION " - a phone's screen as a Wayland socket\n"
          "by ravindu644\n"
          "\n"
          "https://github.com/ravindu644/zygone\n"
          "Built on: %.4s%s %s (%s)\n"
          "\n",
          __DATE__, __DATE__ + 4 + (__DATE__[4] == ' '), __TIME__, ZG_GIT_REV);
  fprintf(
      to,
      "  zygone check                    can this phone do it? changes "
      "nothing\n"
      "  zygone start -n NAME            for a running Droidspaces container\n"
      "  zygone start -t -n NAME         Android stops, NAME boots, and back "
      "after it\n"
      "  zygone start --root DIR         for a chroot or any other root "
      "folder\n"
      "  zygone clawd [-n NAME] [SECS]   shows Clawd, from inside NAME if "
      "given\n"
      "  zygone mouse PERCENT            its speed, 10 to 1000, 150 at first\n"
      "  zygone touchpad on|off          the touchscreen moves the mouse. Or "
      "tap it\n"
      "                                  with three fingers\n"
      "  zygone rotate 0|90|180|270      turns the picture clockwise; the "
      "desktop\n"
      "                                  sees a panel of that shape\n"
      "  zygone scale PERCENT            shows the picture larger, 50 to 300, "
      "100\n"
      "                                  at first. Below 100, smaller and "
      "sharper\n"
      "  zygone show                     the guest again, after Back to "
      "Android\n"
      "  zygone stop | status | help\n"
      "\n"
      "  -t, --takeover      stop Android's UI while the guest is shown. Open "
      "apps close.\n"
      "  -f, --foreground    do not go to the background\n"
      "\n"
      "start waits until something in the guest connects. Back to Android in "
      "the\nmenu, or Volume Down held for 5 seconds, ends a takeover; without "
      "one, Android\nshows again and the guest waits for zygone show.\n");
}

int main(int argc, char **argv) {
  static const struct option options[] = {
      {"name", required_argument, NULL, 'n'},
      {"root", required_argument, NULL, 'r'},
      {"takeover", no_argument, NULL, 't'},
      {"foreground", no_argument, NULL, 'f'},
      {"help", no_argument, NULL, 'h'},
      {NULL, 0, NULL, 0},
  };
  struct session session = {0};
  setvbuf(stdout, NULL, _IOLBF, 0); /* so a log keeps the order of events */
  /* We run programs by name, as root. Not with what the caller's shell had. */
  setenv("PATH",
         "/product/bin:/apex/com.android.runtime/bin:/apex/com.android.art/bin:"
         "/system_ext/bin:/system/bin:/system/xbin:/odm/bin:/vendor/bin:"
         "/vendor/xbin",
         1);
  unsetenv("LD_PRELOAD");
  unsetenv("LD_LIBRARY_PATH");
  int option;
  while ((option = getopt_long(argc, argv, "n:r:tfh", options, NULL)) != -1) {
    switch (option) {
    case 'n':
      session.target.container = optarg;
      break;
    case 'r':
      session.target.root = optarg;
      break;
    case 't':
      session.takeover = true;
      break;
    case 'f':
      session.foreground = true;
      break;
    case 'h':
      usage(stdout);
      return 0;
    default:
      usage(stderr);
      return 2;
    }
  }
  const char *command = optind < argc ? argv[optind++] : "help";
  const char *extra = optind < argc ? argv[optind++] : NULL;
  const bool clawd = !strcmp(command, "clawd"),
             mouse = !strcmp(command, "mouse"),
             touchpad = !strcmp(command, "touchpad"),
             rotate = !strcmp(command, "rotate"),
             scale = !strcmp(command, "scale");
  if (optind < argc ||
      (extra && !clawd && !mouse && !touchpad && !rotate && !scale) ||
      (session.target.container && session.target.root)) {
    usage(stderr);
    return 2;
  }
  if (!strcmp(command, "help")) {
    usage(stdout);
    return 0;
  }
  if (getuid() != 0) {
    fprintf(stderr, "zygone needs root\n");
    return 1;
  }
  if (!strcmp(command, "check"))
    return check();
  if (!strcmp(command, "stop"))
    return session_stop();
  if (!strcmp(command, "status"))
    return session_status();
  if (!strcmp(command, "show"))
    return session_show();
  if (mouse && extra && atoi(extra) >= MOUSE_LEAST && atoi(extra) <= MOUSE_MOST)
    return session_mouse(atoi(extra));
  if (touchpad && extra && (!strcmp(extra, "on") || !strcmp(extra, "off")))
    return session_touchpad(!strcmp(extra, "on"));
  if (rotate && extra &&
      (!strcmp(extra, "0") || !strcmp(extra, "90") || !strcmp(extra, "180") ||
       !strcmp(extra, "270")))
    return session_rotate(atoi(extra));
  if (scale && extra && atoi(extra) >= ZOOM_LEAST && atoi(extra) <= ZOOM_MOST)
    return session_scale(atoi(extra));
  if (clawd) {
    session.foreground = true;
    session.clawd_seconds = extra ? atoi(extra) : 15;
    if (session.clawd_seconds < 1) {
      usage(stderr);
      return 2;
    }
    if (!session.target.container && !session.target.root) {
      mkdir(ZG_DIR, 0755);
      mkdir(OWN_ROOT, 0755);
      session.target.root = OWN_ROOT;
    }
    return session_start(&session);
  }
  if (!strcmp(command, "start") &&
      (session.target.container || session.target.root))
    return session_start(&session);
  usage(stderr);
  return 2;
}
