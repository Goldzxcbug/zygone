/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The server on a panel that is a file, so stock clients can test it on any
 * Linux machine.
 *
 * usage: fake-panel SOCKET WIDTH HEIGHT HZ IMAGE [TOUCH_FIFO]
 *
 * IMAGE always holds the last frame, RGBA rows padded by PAD pixels as phones
 * do. TOUCH_FIFO takes struct input_event, with axes as large as the panel.
 * Prints "picture" when a client first has one, and "frames N" at the end. */
#include "../src/server/server.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <unistd.h>

#define PAD 16

static uint32_t *pixels;
static unsigned long frames;
static struct server *server;

static uint32_t *lock(struct panel *panel, struct rect *damage, int *stride) {
  (void)damage;
  *stride = panel->width + PAD;
  return pixels;
}

static void post(struct panel *panel) {
  (void)panel;
  frames++;
}

static void picture(void *data) {
  (void)data;
  puts("picture");
  fflush(stdout);
  server_show(server);
}

int main(int argc, char **argv) {
  if (argc < 6 || argc > 8) {
    fprintf(stderr,
            "usage: %s SOCKET WIDTH HEIGHT HZ IMAGE [TOUCH_FIFO "
            "[DEVICE_FIFO]]\n",
            argv[0]);
    return 2;
  }
  struct panel panel = {.width = atoi(argv[2]),
                        .height = atoi(argv[3]),
                        .hz = atoi(argv[4]),
                        .top = getenv("TOP") ? atoi(getenv("TOP")) : 0,
                        .width_mm = 70,
                        .height_mm = 150,
                        .gpu = makedev(226, 128),
                        .lock = lock,
                        .post = post};
  const size_t size = (size_t)(panel.width + PAD) * (size_t)panel.height * 4;
  const int image = open(argv[5], O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (image < 0 || ftruncate(image, (off_t)size) < 0 ||
      (pixels = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, image,
                     0)) == MAP_FAILED) {
    perror(argv[5]);
    return 1;
  }
  struct sockaddr_un address = {.sun_family = AF_UNIX};
  strncpy(address.sun_path, argv[1], sizeof(address.sun_path) - 1);
  unlink(argv[1]);
  const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  if (fd < 0 || bind(fd, (struct sockaddr *)&address, sizeof(address)) < 0 ||
      listen(fd, 16) < 0) {
    perror(argv[1]);
    return 1;
  }
  server = server_create(
      fd, &panel,
      &(struct server_events){.picture = picture, .empty_ms = 2000});
  if (!server)
    return 1;
  if (argc >= 7) {
    /* Read and write, so the server never sees the end of the fifo between two
     * writers. */
    const int touch = open(argv[6], O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (touch < 0 || !server_add_touch(server, touch, panel.width - 1,
                                       panel.top + panel.height - 1)) {
      perror(argv[6]);
      return 1;
    }
  }
  if (argc == 8 &&
      !server_add_device(server, open(argv[7], O_RDWR | O_NONBLOCK | O_CLOEXEC),
                         true, true)) {
    perror(argv[7]);
    return 1;
  }
  if (getenv("SPEED"))
    server_mouse_speed(server, atoi(getenv("SPEED")));
  server_run(server);
  server_destroy(server);
  printf("frames %lu\n", frames);
  return 0;
}
