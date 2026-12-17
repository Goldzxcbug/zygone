/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* The server inside app_process: draws into a SurfaceFlinger layer that
 * Screen.java made. */
#include "../include/control.h"
#include "server.h"

#include <android/log.h>
#include <android/native_window_jni.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "zygone", __VA_ARGS__)

struct screen {
  struct panel panel; /* first, so a panel is a screen */
  ANativeWindow *window;
  struct server *server;
  int control_fd;
  JNIEnv *env;
  jclass java;
  jmethodID show;
};

static uint32_t *lock(struct panel *panel, struct rect *damage, int *stride) {
  struct screen *screen = (struct screen *)panel;
  ANativeWindow_Buffer buffer;
  ARect dirty = {damage->x1, damage->y1, damage->x2, damage->y2};
  /* Waits for a free buffer, so this also keeps us at the panel's pace. */
  const int error = ANativeWindow_lock(screen->window, &buffer, &dirty);
  if (error || buffer.width != panel->width || buffer.height != panel->height) {
    LOGE("cannot draw: error %d, buffer %dx%d", error, buffer.width,
         buffer.height);
    return NULL;
  }
  *damage = (struct rect){dirty.left, dirty.top, dirty.right, dirty.bottom};
  *stride = buffer.stride;
  return buffer.bits;
}

static void post(struct panel *panel) {
  ANativeWindow_unlockAndPost(((struct screen *)panel)->window);
}

static void picture(void *data) {
  const struct screen *screen = data;
  const char message = CONTROL_PICTURE;
  if (send(screen->control_fd, &message, 1, MSG_NOSIGNAL) != 1)
    server_stop(screen->server);
}

static void control(int fd, void *data) {
  struct screen *screen = data;
  struct control_show show;
  struct iovec iov = {&show, sizeof(show)};
  union {
    char bytes[CMSG_SPACE(sizeof(int))];
    struct cmsghdr align;
  } ancillary;
  struct msghdr message = {.msg_iov = &iov,
                           .msg_iovlen = 1,
                           .msg_control = &ancillary,
                           .msg_controllen = sizeof(ancillary)};
  if (recvmsg(fd, &message, MSG_CMSG_CLOEXEC) != (ssize_t)sizeof(show)) {
    server_stop(screen->server); /* zygone is gone */
    return;
  }
  const struct cmsghdr *header = CMSG_FIRSTHDR(&message);
  if (header && header->cmsg_level == SOL_SOCKET &&
      header->cmsg_type == SCM_RIGHTS) {
    int touch;
    memcpy(&touch, CMSG_DATA(header), sizeof(touch));
    if (!server_add_touch(screen->server, touch, show.touch_max_x,
                          show.touch_max_y))
      close(touch);
  }
  (*screen->env)
      ->CallStaticVoidMethod(screen->env, screen->java, screen->show,
                             show.backlight);
  if ((*screen->env)->ExceptionCheck(screen->env)) {
    (*screen->env)->ExceptionDescribe(screen->env);
    server_stop(screen->server);
    return;
  }
  server_show(screen->server);
}

JNIEXPORT jboolean JNICALL Java_zygone_Screen_serve(
    JNIEnv *env, jclass java, jobject surface, jint listen_fd, jint control_fd,
    jint width, jint height, jint hz, jint width_mm, jint height_mm,
    jint empty_ms) {
  struct screen screen = {
      .panel = {width, height, hz, width_mm, height_mm, lock, post},
      .window = ANativeWindow_fromSurface(env, surface),
      .control_fd = control_fd,
      .env = env,
      .java = java,
      .show = (*env)->GetStaticMethodID(env, java, "show", "(I)V"),
  };
  if (!screen.window || !screen.show ||
      ANativeWindow_setBuffersGeometry(screen.window, width, height,
                                       WINDOW_FORMAT_RGBA_8888) != 0)
    return JNI_FALSE;
  screen.server = server_create(listen_fd, &screen.panel,
                                &(struct server_events){.picture = picture,
                                                        .data = &screen,
                                                        .empty_ms = empty_ms});
  if (!screen.server)
    return JNI_FALSE;
  server_watch(screen.server, control_fd, control, &screen);
  server_run(screen.server);
  server_destroy(screen.server);
  ANativeWindow_release(screen.window);
  return JNI_TRUE;
}
