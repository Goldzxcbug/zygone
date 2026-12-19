/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "zygone.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

void close_from(int first) {
  DIR *dir = opendir("/proc/self/fd");
  const struct dirent *entry;
  for (int fd = first; !dir && fd < 1024; fd++) /* a bare chroot has no /proc */
    close(fd);
  while (dir && (entry = readdir(dir))) {
    const int fd = atoi(entry->d_name);
    if (fd >= first && fd != dirfd(dir))
      close(fd);
  }
  if (dir)
    closedir(dir);
}

int run(char *out, size_t size, const char *const argv[]) {
  int pipe_fds[2];
  if (pipe2(pipe_fds, O_CLOEXEC) < 0)
    return -1;
  const pid_t pid = fork();
  if (pid == 0) {
    const int null = open("/dev/null", O_RDWR);
    dup2(null, STDIN_FILENO);
    dup2(null, STDERR_FILENO);
    dup2(out ? pipe_fds[1] : null, STDOUT_FILENO);
    close_from(3);
    sigset_t none;
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, NULL);
    execvp(argv[0], (char *const *)argv);
    _exit(127);
  }
  close(pipe_fds[1]);
  size_t used = 0;
  char rest[512];
  for (;;) {
    /* Reads to the end even when out is full, or the program would block. */
    const bool fits = out && used + 1 < size;
    const ssize_t n = read(pipe_fds[0], fits ? out + used : rest,
                           fits ? size - used - 1 : sizeof(rest));
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0)
      break;
    if (fits)
      used += (size_t)n;
  }
  close(pipe_fds[0]);
  if (out && size > 0) {
    while (used > 0 && out[used - 1] == '\n')
      used--;
    out[used] = '\0';
  }
  int status;
  if (pid < 0)
    return -1;
  while (waitpid(pid, &status, 0) < 0)
    if (errno != EINTR)
      return -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

void end_child(pid_t pid) {
  kill(pid, SIGTERM);
  for (int i = 0; i < 20; i++) {
    if (waitpid(pid, NULL, WNOHANG) != 0)
      return;
    usleep(100000);
  }
  kill(pid, SIGKILL);
  waitpid(pid, NULL, 0);
}

#define AID_SYSTEM 1000
#define AID_GRAPHICS 1003

void exec_java(int fds, const char *const argv[]) {
  const char *all[24] = {"app_process", "/"};
  int i = 0;
  for (; i < 21 && argv[i]; i++)
    all[2 + i] = argv[i];
  if (argv[i]) { /* cut short, the program would read the wrong values */
    fprintf(stderr, "app_process: too many arguments\n");
    _exit(127);
  }
  close_from(fds);
  sigset_t none;
  sigemptyset(&none);
  sigprocmask(SIG_SETMASK, &none, NULL);
  setenv("CLASSPATH", PAYLOAD_JAR, 1);
  const gid_t groups[] = {AID_GRAPHICS};
  if (setgroups(1, groups) < 0 ||
      setresgid(AID_SYSTEM, AID_SYSTEM, AID_SYSTEM) < 0 ||
      setresuid(AID_SYSTEM, AID_SYSTEM, AID_SYSTEM) < 0) {
    perror("become the system user");
    _exit(1);
  }
  execv("/system/bin/app_process", (char *const *)all);
  perror("app_process");
  _exit(127);
}

bool send_fd(int socket, const void *data, size_t size, int fd) {
  struct iovec iov = {(void *)data, size};
  union {
    char bytes[CMSG_SPACE(sizeof(int))];
    struct cmsghdr align;
  } control = {{0}};
  struct msghdr message = {.msg_iov = &iov, .msg_iovlen = 1};
  if (fd >= 0) {
    message.msg_control = &control;
    message.msg_controllen = sizeof(control);
    struct cmsghdr *header = CMSG_FIRSTHDR(&message);
    header->cmsg_level = SOL_SOCKET;
    header->cmsg_type = SCM_RIGHTS;
    header->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(header), &fd, sizeof(fd));
  }
  return sendmsg(socket, &message, MSG_NOSIGNAL) == (ssize_t)size;
}

int receive_fd(int socket) {
  char byte;
  struct iovec iov = {&byte, 1};
  union {
    char bytes[CMSG_SPACE(sizeof(int))];
    struct cmsghdr align;
  } control;
  struct msghdr message = {.msg_iov = &iov,
                           .msg_iovlen = 1,
                           .msg_control = &control,
                           .msg_controllen = sizeof(control)};
  if (recvmsg(socket, &message, MSG_CMSG_CLOEXEC) != 1)
    return -1;
  const struct cmsghdr *header = CMSG_FIRSTHDR(&message);
  if (!header || header->cmsg_level != SOL_SOCKET ||
      header->cmsg_type != SCM_RIGHTS)
    return -1;
  int fd;
  memcpy(&fd, CMSG_DATA(header), sizeof(fd));
  return fd;
}

int borrow_device(pid_t pid, const char *device) {
  struct stat want, has;
  char path[64];
  int fd = -1;
  /* Before its files are looked at, so that they stay the same process's. */
  const int process = (int)syscall(SYS_pidfd_open, pid, 0);
  snprintf(path, sizeof(path), "/proc/%d/fd", (int)pid);
  DIR *files = process >= 0 && stat(device, &want) == 0 ? opendir(path) : NULL;
  const struct dirent *file;
  while (files && fd < 0 && (file = readdir(files))) {
    if (fstatat(dirfd(files), file->d_name, &has, 0) == 0 &&
        S_ISCHR(has.st_mode) && has.st_rdev == want.st_rdev)
      fd = (int)syscall(SYS_pidfd_getfd, process, atoi(file->d_name), 0);
  }
  if (files)
    closedir(files);
  if (process >= 0)
    close(process);
  return fd;
}

bool write_file(const char *path, const void *data, size_t size, mode_t mode) {
  unlink(path);
  const int fd =
      open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, mode);
  const bool ok = fd >= 0 && write(fd, data, size) == (ssize_t)size &&
                  fchmod(fd, mode) == 0;
  if (!ok)
    perror(path);
  if (fd >= 0)
    close(fd);
  return ok;
}
