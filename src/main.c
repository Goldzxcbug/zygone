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
          C_BOLD "Zygone v" ZG_VERSION
                 " - a phone's screen as a Wayland socket" C_RESET "\n"
                 "by " C_CYAN "ravindu644" C_RESET "\n"
                 "\n" C_BLUE "https://github.com/ravindu644/zygone" C_RESET
                 "\n" C_DIM "Built on: %.4s%s %s (%s)" C_RESET "\n\n",
          __DATE__, __DATE__ + 4 + (__DATE__[4] == ' '), __TIME__, ZG_GIT_REV);
  fprintf(
      to,
      "Usage: zygone [options] <command> [args]\n\n" C_BOLD "Commands:" C_RESET
      "\n"
      "  check                     Check whether this phone can do it, "
      "changing nothing\n"
      "  start                     Show a guest: -n NAME or --root DIR\n"
      "  clawd [SECONDS]           Show Clawd, the test program, 15 seconds "
      "at first\n"
      "  show                      Show the guest again after Back to "
      "Android\n"
      "  stop                      End a running zygone\n"
      "  status                    Say whether zygone runs, and where its log "
      "is\n"
      "  help                      Show this help\n\n" C_BOLD
      "Settings:" C_RESET "\n"
      "  mouse PERCENT             The mouse's speed, 10 to 1000, 150 at "
      "first\n"
      "  touchpad on|off           The touchscreen moves the mouse. Or tap it "
      "with three\n"
      "                            fingers\n"
      "  rotate 0|90|180|270       Turn the picture clockwise. The desktop "
      "sees "
      "a screen\n"
      "                            of that shape\n"
      "  scale PERCENT             Show the picture larger, 50 to 300, 100 at "
      "first. Below\n"
      "                            100, smaller and sharper\n\n" C_BOLD
      "Options:" C_RESET "\n"
      "  -n, --name=NAME           A running Droidspaces container\n"
      "  -r, --root=DIR            A chroot, or any other root folder\n"
      "  -t, --takeover            Stop Android's UI while the guest is shown. "
      "Open apps\n"
      "                            close, and -n NAME boots with it\n"
      "  -f, --foreground          Stay in the foreground\n"
      "  -h, --help                Show this help\n\n"
      "start waits until something in the guest connects. Back to Android in "
      "the menu,\nor Volume Down held for 5 seconds, ends a takeover; without "
      "one, Android shows\nagain and the guest waits for 'zygone show'. "
      "Settings are kept, and a running\nzygone changes at once.\n");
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
  static const char optstring[] = "n:r:tfh";
  static const char *const commands[] = {"check",    "start",  "clawd", "show",
                                         "stop",     "status", "help",  "mouse",
                                         "touchpad", "rotate", "scale", NULL};
  int option;
  opterr = 0; /* the mistakes are told below, as Droidspaces tells them */
  while ((option = getopt_long(argc, argv, optstring, options, NULL)) != -1) {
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
      cli_bad_option(argv, options, optstring);
      return 2;
    }
  }
  const char *command = optind < argc ? argv[optind++] : "help";
  const char *extra = optind < argc ? argv[optind++] : NULL;
  if (!cli_known_command(command, commands))
    return 2;
  const bool clawd = !strcmp(command, "clawd"),
             mouse = !strcmp(command, "mouse"),
             touchpad = !strcmp(command, "touchpad"),
             rotate = !strcmp(command, "rotate"),
             scale = !strcmp(command, "scale");
  if (optind < argc ||
      (extra && !clawd && !mouse && !touchpad && !rotate && !scale)) {
    cli_error("Too many arguments for '%s'. Run 'zygone help' for usage.",
              command);
    return 2;
  }
  if (session.target.container && session.target.root) {
    cli_error("-n and --root cannot go together: one guest at a time");
    return 2;
  }
  if (!strcmp(command, "help")) {
    usage(stdout);
    return 0;
  }
  /* Each value is checked before root is, so a typo is told on any shell. */
  if (mouse &&
      !(extra && atoi(extra) >= MOUSE_LEAST && atoi(extra) <= MOUSE_MOST)) {
    cli_error("mouse needs a speed in percent, from %d to %d", MOUSE_LEAST,
              MOUSE_MOST);
    return 2;
  }
  if (touchpad && !(extra && (!strcmp(extra, "on") || !strcmp(extra, "off")))) {
    cli_error("touchpad needs on or off");
    return 2;
  }
  if (rotate && !(extra && (!strcmp(extra, "0") || !strcmp(extra, "90") ||
                            !strcmp(extra, "180") || !strcmp(extra, "270")))) {
    cli_error("rotate needs 0, 90, 180 or 270");
    return 2;
  }
  if (scale &&
      !(extra && atoi(extra) >= ZOOM_LEAST && atoi(extra) <= ZOOM_MOST)) {
    cli_error("scale needs a percent, from %d to %d", ZOOM_LEAST, ZOOM_MOST);
    return 2;
  }
  if (clawd && extra && atoi(extra) < 1) {
    cli_error("clawd's seconds must be a number, 1 or more");
    return 2;
  }
  if (!strcmp(command, "start") && !session.target.container &&
      !session.target.root) {
    cli_error("start needs a guest: -n NAME or --root DIR");
    return 2;
  }
  if (getuid() != 0) {
    cli_error("zygone needs root");
    return 1;
  }
  /* Every command keeps something in that folder. The program itself put there,
   * by the same name, takes its place: "lock: Not a directory" otherwise. */
  struct stat dir;
  if (stat(ZG_DIR, &dir) == 0 && !S_ISDIR(dir.st_mode)) {
    cli_error(
        "%s is a file, and Zygone keeps its own folder by that name. If it "
        "is zygone itself, move it: /data/local/tmp/zygone, for one",
        ZG_DIR);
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
  if (mouse)
    return session_mouse(atoi(extra));
  if (touchpad)
    return session_touchpad(!strcmp(extra, "on"));
  if (rotate)
    return session_rotate(atoi(extra));
  if (scale)
    return session_scale(atoi(extra));
  /* start and clawd draw: what they cannot do without is tested every time */
  if (!check_ready())
    return 1;
  if (clawd) {
    session.foreground = true;
    session.clawd_seconds = extra ? atoi(extra) : 15;
    if (!session.target.container && !session.target.root) {
      mkdir(ZG_DIR, 0755);
      mkdir(OWN_ROOT, 0755);
      session.target.root = OWN_ROOT;
    }
  }
  return session_start(&session);
}
