/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* Waits for a guest, gives it the panel, and takes the panel back. */
#include "zygone.h"

#include "../clawd/clawd.h"
#include "control.h"
#include "guest_files.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define LOCK ZG_DIR "/lock"
#define LOG ZG_DIR "/log"
#define AID_SYSTEM 1000
#define AID_GRAPHICS 1003

/* After Volume Down, a desktop that restarts itself must not take the panel
 * right back. */
#define REST_SECONDS 5

static sigset_t blocked;

static pid_t start_screen(const struct screen_info *screen, int listen_fd,
                          int control_fd) {
  const pid_t pid = fork();
  if (pid != 0)
    return pid;
  char numbers[7][12];
  /* Out of the way first: one of these may be 3 or 4 itself. */
  const int listen_copy = fcntl(listen_fd, F_DUPFD, 10),
            control_copy = fcntl(control_fd, F_DUPFD, 10);
  dup2(listen_copy, 3);
  dup2(control_copy, 4);
  close_from(5);
  const int values[] = {3,
                        4,
                        screen->width,
                        screen->height,
                        screen->hz,
                        screen->width_mm,
                        screen->height_mm};
  for (int i = 0; i < 7; i++)
    snprintf(numbers[i], sizeof(numbers[i]), "%d", values[i]);
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, NULL);
  setenv("CLASSPATH", PAYLOAD_JAR, 1);
  /* It reads messages from a guest we may not trust, so it is not root.
   * SurfaceFlinger accepts the system user without asking system_server, which
   * may be gone. */
  const gid_t groups[] = {AID_GRAPHICS};
  if (setgroups(1, groups) < 0 ||
      setresgid(AID_SYSTEM, AID_SYSTEM, AID_SYSTEM) < 0 ||
      setresuid(AID_SYSTEM, AID_SYSTEM, AID_SYSTEM) < 0) {
    perror("become the system user");
    _exit(1);
  }
  execl("/system/bin/app_process", "app_process", "/", "zygone.Screen",
        PAYLOAD_LIB, numbers[0], numbers[1], numbers[2], numbers[3], numbers[4],
        numbers[5], numbers[6], (char *)NULL);
  perror("app_process");
  _exit(127);
}

static void end_child(pid_t pid) {
  kill(pid, SIGTERM);
  for (int i = 0; i < 20; i++) {
    if (waitpid(pid, NULL, WNOHANG) != 0)
      return;
    usleep(100000);
  }
  kill(pid, SIGKILL);
  waitpid(pid, NULL, 0);
}

enum end { END_GUEST, END_VOLUME_DOWN, END_STOPPED, END_FAILED };

/* One visit of a guest, from its first connection until the panel is Android's
 * again. */
static enum end visit(const struct session *session, int listen_fd,
                      int signal_fd) {
  struct screen_info screen;
  int pair[2];
  if (!screen_read(&screen) ||
      socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) < 0)
    return END_FAILED;
  const pid_t pid = start_screen(&screen, listen_fd, pair[1]);
  close(pair[1]);
  if (pid < 0) {
    close(pair[0]);
    return END_FAILED;
  }
  struct input input = {.touch = -1};
  bool ours = false;
  enum end end = END_GUEST;

  for (bool done = false; !done;) {
    struct pollfd fds[2 + MAX_KEYS] = {{.fd = pair[0], .events = POLLIN},
                                       {.fd = signal_fd, .events = POLLIN}};
    for (int i = 0; i < input.key_count; i++)
      fds[2 + i] = (struct pollfd){.fd = input.keys[i], .events = POLLIN};
    if (poll(fds, (nfds_t)(2 + input.key_count), 2000) < 0 && errno != EINTR)
      break;
    if (ours)
      takeover_tick();
    for (int i = 0; i < input.key_count; i++) {
      if (fds[2 + i].revents && input_volume_down(input.keys[i])) {
        printf("Volume Down\n");
        end = END_VOLUME_DOWN;
        done = true;
      }
    }
    struct signalfd_siginfo info;
    if (fds[1].revents &&
        read(signal_fd, &info, sizeof(info)) == (ssize_t)sizeof(info) &&
        info.ssi_signo != SIGCHLD) {
      end = END_STOPPED;
      done = true;
    }
    char message;
    if (!fds[0].revents || done)
      continue;
    if (recv(pair[0], &message, 1, 0) != 1 || message != CONTROL_PICTURE) {
      done = true; /* the last window is gone, or the screen process is */
      continue;
    }
    struct control_show show = {.backlight = -1};
    if (session->takeover && !ours) {
      ours = true;
      show.backlight = take_over();
    }
    if (input_open(&input, true)) {
      show.touch_max_x = input.max_x;
      show.touch_max_y = input.max_y;
    } else {
      fprintf(stderr, "no touch: there is no touchscreen, or no Volume Down "
                      "key to get it back with\n");
    }
    printf("showing the guest, %dx%d at %d Hz\n", screen.width, screen.height,
           screen.hz);
    if (!send_fd(pair[0], &show, sizeof(show), input.touch))
      done = true;
  }
  input_close(&input);
  end_child(pid);
  close(pair[0]);
  if (ours)
    give_back();
  return end;
}

static void drain(int listen_fd) {
  for (int i = 0; i < REST_SECONDS * 10; i++) {
    struct pollfd fd = {.fd = listen_fd, .events = POLLIN};
    if (poll(&fd, 1, 100) > 0) {
      const int client = accept4(listen_fd, NULL, NULL, SOCK_CLOEXEC);
      if (client >= 0)
        close(client);
    }
  }
}

static int run_clawd(void *data) {
  return clawd_run(GUEST_SOCKET, *(const int *)data);
}

static int serve(const struct session *session, int listen_fd) {
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGTERM);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGHUP);
  sigprocmask(SIG_BLOCK, &signals, &blocked);
  const int signal_fd = signalfd(-1, &signals, SFD_CLOEXEC);
  int status = 0;
  pid_t clawd = -1;
  if (session->clawd_seconds)
    clawd = target_fork(&session->target, run_clawd,
                        (void *)&session->clawd_seconds, -1);

  for (bool stop = false; !stop;) {
    struct pollfd fds[] = {{.fd = listen_fd, .events = POLLIN},
                           {.fd = signal_fd, .events = POLLIN}};
    if (poll(fds, 2, -1) < 0 && errno != EINTR)
      break;
    if (fds[1].revents)
      break;
    if (!fds[0].revents)
      continue;
    const enum end end = visit(session, listen_fd, signal_fd);
    fflush(NULL);
    if (end == END_STOPPED || session->clawd_seconds)
      stop = true;
    else if (end != END_GUEST)
      drain(listen_fd);
    if (end == END_FAILED)
      status = 1;
  }
  if (clawd > 0) {
    int clawd_status;
    for (int i = 0; i < 20 && waitpid(clawd, &clawd_status, WNOHANG) == 0; i++)
      usleep(100000);
    kill(clawd, SIGKILL);
  }
  close(signal_fd);
  return status;
}

/* Held for as long as zygone runs. Its content is the pid. */
static int take_lock(void) {
  if (mkdir(ZG_DIR, 0755) < 0 && errno != EEXIST) {
    perror(ZG_DIR);
    return -1;
  }
  chmod(ZG_DIR, 0755);
  const int fd = open(LOCK, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (fd < 0)
    perror(LOCK);
  else if (flock(fd, LOCK_EX | LOCK_NB) == 0)
    return fd;
  else
    fprintf(stderr, "zygone is already running, see 'zygone status'\n");
  if (fd >= 0)
    close(fd);
  return -1;
}

static pid_t running_pid(void) {
  char text[16] = "";
  const int fd = open(LOCK, O_RDWR | O_CLOEXEC);
  if (fd < 0)
    return 0;
  const bool held = flock(fd, LOCK_EX | LOCK_NB) < 0;
  const ssize_t n = read(fd, text, sizeof(text) - 1);
  close(fd);
  return held && n > 0 ? atoi(text) : 0;
}

int session_start(const struct session *session) {
  const int lock = take_lock();
  if (lock < 0)
    return 1;
  struct screen_info screen;
  if (!payload_unpack() || !screen_read(&screen))
    return 1;
  const int listen_fd = target_listen(&session->target);
  if (listen_fd < 0)
    return 1;

  if (!session->foreground) {
    printf("waiting for a guest. In it, run:  . " GUEST_ENV
           "\nthen start a Wayland desktop, or Xwayland.\n");
    fflush(stdout);
    if (daemon(0, 1) < 0) {
      perror("daemon");
      return 1;
    }
    const int log = open(LOG, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    const int null = open("/dev/null", O_RDWR | O_CLOEXEC);
    dup2(null, STDIN_FILENO);
    dup2(log, STDOUT_FILENO);
    dup2(log, STDERR_FILENO);
    setvbuf(stdout, NULL, _IOLBF, 0);
  }
  char pid[16];
  const int size = snprintf(pid, sizeof(pid), "%d\n", (int)getpid());
  if (ftruncate(lock, 0) < 0 || pwrite(lock, pid, (size_t)size, 0) != size)
    perror(LOCK);

  const int status = serve(session, listen_fd);
  close(listen_fd);
  target_clean(&session->target);
  unlink(PAYLOAD_JAR);
  unlink(PAYLOAD_LIB);
  return status;
}

int session_stop(void) {
  const pid_t pid = running_pid();
  if (!pid) {
    printf("not running\n");
    return 0;
  }
  if (kill(pid, SIGTERM) < 0) {
    perror("stop");
    return 1;
  }
  for (int i = 0; i < 150; i++) {
    if (!running_pid()) {
      printf("stopped\n");
      return 0;
    }
    usleep(100000);
  }
  fprintf(stderr, "pid %d did not stop within 15 seconds\n", (int)pid);
  return 1;
}

int session_status(void) {
  const pid_t pid = running_pid();
  if (pid)
    printf("running, pid %d, log in " LOG "\n", (int)pid);
  else
    printf("not running\n");
  return pid ? 0 : 1;
}
