/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Stops Android's UI, and always brings it back: when asked, and when zygone
 * dies. */
#include "zygone.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define WAKELOCK "zygone"
#define MAX_DOGS 4
#define MAX_LINKS 128
/* Samsung only. Not 0 while the phone is locked: the kernel then ignores a
 * mouse that is plugged in. Android sets it again when it starts. */
#define USB_LOCK "/sys/class/usb_notify/usb_control/usb_sl"

static struct {
  bool secondary; /* a second zygote ran: phones have one or two */
  char boot_animation[16];
  char dogs[MAX_DOGS][64]; /* watchdogs that system_server fed */
  int dog_count, watcher_pipe;
  pid_t stand_in;
  int stand_in_pipe; /* it ends when this closes */
  const char *container;
  char links[MAX_LINKS][16]; /* network interfaces that were there before */
  int link_count;
} state;

static void write_to(const char *path, const char *text) {
  const int fd = open(path, O_WRONLY | O_CLOEXEC);
  if (fd < 0 || write(fd, text, strlen(text)) < 0)
    perror(path);
  if (fd >= 0)
    close(fd);
}

/* Not "is it running": one that init is just restarting has to come back too,
 * or the boot animation plays for ever. */
static bool exists(const char *service) {
  char name[64], value[32];
  snprintf(name, sizeof(name), "init.svc.%s", service);
  return RUN(value, sizeof(value), "getprop", name) == 0 && value[0];
}

/* RescueParty takes five starts of system_server in ten minutes for a crash
 * loop. It then reboots the phone, and its last step is a factory reset.
 * Android 15 renamed its properties, and some phones have both names. */
static const char *const START_COUNTS[] = {"crashrecovery.rescue_boot_count",
                                           "sys.rescue_boot_count"};
static const char *const RESCUE_COUNTS[] = {
    "crashrecovery.boot_mitigation_count", "sys.boot_mitigation_count"};

/* Since Android 15 the count is in a file the property no longer follows: see
 * Watchdog.java, which ends with 10 more than this. 0 safe, 1 not, 2 not known,
 * which is also what it is when Java did not run. */
#define MITIGATIONS "/metadata/watchdog/mitigation_count.txt"

static int watchdog(void) {
  /* Asked here, as root: a phone without the file is safe, and Java, the system
   * user, might not be let into the folder to see that. */
  if (access(MITIGATIONS, F_OK) < 0 && errno == ENOENT)
    return 0;
  char start[32] = "0", now[32];
  struct timespec
      t; /* SystemClock.uptimeMillis(), which PackageWatchdog uses */
  clock_gettime(CLOCK_MONOTONIC, &t);
  snprintf(now, sizeof(now), "%lld", t.tv_sec * 1000LL + t.tv_nsec / 1000000);
  if (RUN(start, sizeof(start), "getprop",
          "crashrecovery.boot_mitigation_start") != 0 ||
      !start[0])
    strcpy(start, "0");
  const pid_t pid = fork();
  if (pid == 0)
    exec_java(3, (const char *const[]){"zygone.Watchdog", MITIGATIONS, now,
                                       start, NULL});
  int status;
  if (pid < 0 || waitpid(pid, &status, 0) != pid || !WIFEXITED(status))
    return 2;
  const int verdict = WEXITSTATUS(status) - 10;
  return verdict == 0 || verdict == 1 ? verdict : 2;
}

bool takeover_allowed(void) {
  char value[32];
  bool acted = false;
  for (int i = 0; i < 2; i++)
    acted |= RUN(value, sizeof(value), "getprop", RESCUE_COUNTS[i]) == 0 &&
             atoi(value) > 0;
  if (acted) { /* Android 14 and older */
    fprintf(stderr,
            "Android's UI stays on: RescueParty has already acted on this "
            "phone, and its next step can be a factory reset. Reboot the "
            "phone first.\n");
    return false;
  }
  const int recent = watchdog();
  if (recent == 1) {
    fprintf(stderr,
            "Android's UI stays on: Android's crash recovery acted on this "
            "phone within the last hour of uptime, and two more starts of its "
            "UI would take its next step, which can be a factory reset. Try "
            "again an hour after that.\n");
    return false;
  }
  if (recent == 2) {
    fprintf(stderr, "Android's UI stays on: whether Android's crash recovery "
                    "acted lately is not known here, see above.\n");
    return false;
  }
  return true;
}

/* init sets this when a system service crashed five times. A system_server that
 * starts and sees it rolls back the phone's system updates and reboots. What
 * crashed meanwhile did so because Android was gone. */
#define CRASHING "sys.init.updatable_crashing"

static void forget_crashes(void) {
  char value[8], name[64] = "";
  if (RUN(value, sizeof(value), "getprop", CRASHING) != 0 ||
      strcmp(value, "1") != 0)
    return;
  RUN(name, sizeof(name), "getprop", CRASHING "_process_name");
  RUN(NULL, 0, "setprop", CRASHING, "0");
  RUN(value, sizeof(value), "getprop", CRASHING);
  fprintf(stderr, "warning: %s kept crashing while Android was gone%s\n", name,
          strcmp(value, "1") ? "" : ", and Android may roll back its updates");
}

/* Again if it fails, as without memory for another process: nobody comes after
 * us. init does nothing about one that runs already. */
static void start(const char *service) {
  for (int i = 0; RUN(NULL, 0, "setprop", "ctl.start", service) != 0 && i < 10;
       i++)
    sleep(1);
}

static void start_ui(void) {
  forget_crashes();
  /* This start is ours and not a crash. Crashes after it still count. */
  char value[32];
  for (int i = 0; i < 2; i++)
    if (RUN(value, sizeof(value), "getprop", START_COUNTS[i]) == 0 && value[0])
      RUN(NULL, 0, "setprop", START_COUNTS[i], "0");
  /* netd remembers the system_server that is gone and refuses the new one,
   * which then crashes once. Android's own `start` command restarts netd too.
   */
  RUN(NULL, 0, "setprop", "ctl.restart", "netd");
  /* The old one asks system_server for a permission while Samsung's waits for
   * it, until Android's watchdog kills that: a second start. A new one waits
   * for system_server first. init restarts it too when the UI dies by itself.
   */
  RUN(NULL, 0, "setprop", "ctl.restart", "cameraserver");
  start("zygote"); /* every phone has it, whatever getprop said */
  if (state.secondary)
    start("zygote_secondary");
}

/* Calls use() for every network interface. */
static void each_link(void (*use)(const char *name)) {
  DIR *dir = opendir("/sys/class/net");
  const struct dirent *entry;
  while (dir && (entry = readdir(dir)))
    if (entry->d_name[0] != '.')
      use(entry->d_name);
  if (dir)
    closedir(dir);
}

static void remember_link(const char *name) {
  if (state.link_count < MAX_LINKS)
    /* A name has at most 15 letters. GCC 14 wants the cut said out loud. */
    snprintf(state.links[state.link_count], sizeof(state.links[0]), "%.*s",
             (int)sizeof(state.links[0]) - 1, name);
  state.link_count++;
}

/* Docker leaves its bridge behind. Those of Droidspaces belong to other
 * containers. */
static void remove_new_link(const char *name) {
  if (state.link_count > MAX_LINKS || !strncmp(name, "ds-", 3))
    return;
  for (int i = 0; i < state.link_count; i++)
    if (!strcmp(state.links[i], name))
      return;
  RUN(NULL, 0, "ip", "link", "del", name);
}

static void step(const char *const argv[]) {
  if (run(NULL, 0, argv) == 0)
    return;
  fprintf(stderr, "warning: failed:");
  for (int i = 0; argv[i]; i++)
    fprintf(stderr, " %s", argv[i]);
  fputc('\n', stderr);
}
#define STEP(...) step((const char *const[]){__VA_ARGS__, NULL})

/* Android's rules stay in the kernel without netd. They block routes that a
 * guest adds, and some name a BPF file that a container does not have, which
 * fails every change to their table. netd makes them all again when it starts.
 *
 * shortcut: not nftables, Android has no tool for it. Needed once a guest with
 * host networking leaves nft rules behind. */
static void empty_network(void) {
  static const char *const tools[] = {"iptables", "ip6tables"};
  static const char *const tables[] = {"filter", "nat", "mangle", "raw"};
  static const char *const chains[] = {"INPUT", "OUTPUT", "FORWARD"};
  static const char *const families[] = {"-4", "-6"};
  char wifi[32];
  for (int i = 0; i < 2; i++) {
    for (int t = 0; t < 4; t++) {
      STEP(tools[i], "-w", "-t", tables[t], "-F");
      STEP(tools[i], "-w", "-t", tables[t], "-X");
    }
    for (int c = 0; c < 3; c++)
      STEP(tools[i], "-w", "-P", chains[c], "ACCEPT");
    const char *const family = families[i];
    STEP("ip", family, "rule", "flush");
    STEP("ip", family, "rule", "add", "pref", "32766", "lookup", "main");
    STEP("ip", family, "rule", "add", "pref", "32767", "lookup", "default");
  }
  /* Down also drops its routes. */
  if (RUN(wifi, sizeof(wifi), "getprop", "wifi.interface") != 0 || !wifi[0])
    strcpy(wifi, "wlan0");
  RUN(NULL, 0, "ip", "link", "set", wifi, "down");
  RUN(NULL, 0, "ip", "-4", "addr", "flush", "dev", wifi);
}

static void bring_back(void) {
  floor_recover(""); /* if zygone died holding it */
  RUN(NULL, 0, "setprop", "debug.sf.boot_animation", state.boot_animation);
  /* SurfaceFlinger only starts it when the UI ends, so the panel would stay
   * black until Android is up. It ends by itself then. */
  RUN(NULL, 0, "setprop", "service.bootanim.exit", "0");
  RUN(NULL, 0, "setprop", "ctl.start", "bootanim");
  /* The guest's own network programs must be gone before netd is back. */
  if (state.container)
    container_stop(state.container);
  each_link(remove_new_link);
  empty_network();
  start_ui();
  write_to("/sys/power/wake_unlock", WAKELOCK);
}

/* A process of its own that outlives us. It reads a pipe whose other end only
 * we have. False when there is none: then nothing may be stopped. */
static bool start_watcher(void) {
  int fds[2], status;
  if (pipe2(fds, O_CLOEXEC) < 0)
    return false;
  const pid_t pid = fork();
  if (pid == 0) {
    const pid_t own = fork();
    if (own != 0)
      _exit(own < 0);
    setsid();
    signal(SIGTERM, SIG_IGN);
    signal(SIGHUP, SIG_IGN);
    signal(SIGPIPE, SIG_IGN); /* a warning to a terminal that went with us */
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    dup2(fds[0], 3);
    close_from(4);
    char byte;
    ssize_t n;
    while ((n = read(3, &byte, 1)) < 0 && errno == EINTR) {
    }
    if (n == 0) /* we died without giving back */
      bring_back();
    _exit(0);
  }
  close(fds[0]);
  if (pid < 0 || waitpid(pid, &status, 0) != pid || status != 0) {
    close(fds[1]);
    return false;
  }
  state.watcher_pipe = fds[1];
  return true;
}

/* See StandIn.java. Started before Android's UI stops, because Java takes a
 * moment, and it waits for a byte to begin. */
static void start_stand_in(void) {
  int fds[2];
  signal(SIGPIPE, SIG_IGN); /* it may be gone when we write to it */
  state.stand_in = -1;
  state.stand_in_pipe = -1;
  if (pipe2(fds, O_CLOEXEC) < 0)
    return;
  state.stand_in = fork();
  if (state.stand_in == 0) {
    dup2(fds[0], STDIN_FILENO);
    exec_java(3, (const char *const[]){"zygone.StandIn", NULL});
  }
  close(fds[0]);
  state.stand_in_pipe = fds[1];
}

static void find_dogs(const char *server_pid) {
  char path[64], target[64];
  snprintf(path, sizeof(path), "/proc/%d/fd", atoi(server_pid));
  DIR *dir = opendir(path);
  const struct dirent *entry;
  state.dog_count = 0;
  while (dir && (entry = readdir(dir)) && state.dog_count < MAX_DOGS) {
    const ssize_t n =
        readlinkat(dirfd(dir), entry->d_name, target, sizeof(target) - 1);
    target[n > 0 ? n : 0] = '\0';
    if (!strncmp(target, "/dev/watchdog", 13) ||
        !strncmp(target, "/dev/softdog", 12))
      strcpy(state.dogs[state.dog_count++], target);
  }
  if (dir)
    closedir(dir);
}

void takeover_tick(void) {
  for (int i = 0; i < state.dog_count; i++)
    write_to(state.dogs[i], "V");
}

int take_over(const char *container) {
  char out[64];
  /* Android puts the touchscreen to sleep with the screen, and nobody would
   * wake it later. */
  RUN(NULL, 0, "input", "keyevent", "KEYCODE_WAKEUP");
  const int backlight = RUN(out, sizeof(out), "settings", "get", "system",
                            "screen_brightness") == 0 &&
                                out[0] >= '0' && out[0] <= '9'
                            ? atoi(out)
                            : 128;
  if (RUN(out, sizeof(out), "pidof", "system_server") == 0)
    find_dogs(out);
  if (RUN(state.boot_animation, sizeof(state.boot_animation), "getprop",
          "debug.sf.boot_animation") != 0)
    state.boot_animation[0] = '\0';
  state.secondary = exists("zygote_secondary");
  state.container = container;
  each_link(remember_link);

  /* First: it must not hold the pipe of the other one. */
  if (!start_watcher()) {
    fprintf(stderr, "Android's UI stays on: no process could be started to "
                    "bring it back\n");
    memset(&state, 0, sizeof(state));
    return -1;
  }
  start_stand_in();
  write_to("/sys/power/wake_lock",
           WAKELOCK); /* system_server was what kept the phone awake */
  /* SurfaceFlinger takes the end of the UI for a reboot, and would play this
   * behind us. */
  RUN(NULL, 0, "setprop", "debug.sf.boot_animation", "0");
  if (state.secondary)
    RUN(NULL, 0, "setprop", "ctl.stop", "zygote_secondary");
  RUN(NULL, 0, "setprop", "ctl.stop", "zygote");
  for (int i = 0; i < 50 && RUN(NULL, 0, "pidof", "system_server") == 0; i++)
    usleep(100000);
  if (write(state.stand_in_pipe, "G", 1) != 1)
    perror("the stand-in for Android's services");
  /* SurfaceFlinger now turns the panel off and on. Only after that does a
   * backlight level stay. */
  sleep(1);
  RUN(NULL, 0, "setprop", "ctl.stop",
      "bootanim"); /* versions that do not know the property */
  RUN(NULL, 0, "setprop", "ctl.stop", "netd");
  for (int i = 0; i < 30 && RUN(NULL, 0, "pidof", "netd") == 0; i++)
    usleep(100000);
  empty_network();
  if (access(USB_LOCK, F_OK) == 0)
    write_to(USB_LOCK, "0");
  takeover_tick();
  printf("Android's UI is stopped, and the network is empty\n");
  return backlight > 255 ? 255 : backlight;
}

void give_back(void) {
  takeover_tick();
  close(state.stand_in_pipe);
  if (state.stand_in > 0)
    end_child(state.stand_in);
  bring_back();
  if (write(state.watcher_pipe, "D", 1) != 1)
    perror("watcher");
  close(state.watcher_pipe);
  memset(&state, 0, sizeof(state));
  printf("Android's UI is starting\n");
}
