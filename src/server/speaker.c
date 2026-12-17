/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "speaker.h"

#include <aaudio/AAudio.h>
#include <android/log.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "zygone", __VA_ARGS__)

#define RATE 48000
#define FRAME 4         /* bytes */
#define PIPE_BYTES 8192 /* 43 ms, and the normal 64 KiB would be 341 */
#define QUIET_MS 2000   /* then the speaker is let go */
#define WRITE_NS 1000000000LL

static AAudioStream *open_stream(void) {
  AAudioStreamBuilder *builder;
  AAudioStream *stream = NULL;
  if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK)
    return NULL;
  AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
  AAudioStreamBuilder_setChannelCount(builder, FRAME / 2);
  AAudioStreamBuilder_setSampleRate(builder, RATE);
  aaudio_result_t result = AAudioStreamBuilder_openStream(builder, &stream);
  AAudioStreamBuilder_delete(builder);
  if (result == AAUDIO_OK)
    result = AAudioStream_requestStart(stream);
  if (result != AAUDIO_OK) {
    LOGE("no sound: %s", AAudio_convertResultToText(result));
    if (stream)
      AAudioStream_close(stream);
    return NULL;
  }
  return stream;
}

static JavaVM *java;

static void *play(void *data) {
  const int fd = (int)(intptr_t)data;
  /* While audioserver opens a stream it asks the service "permission", and
   * binder hands that to the thread that waits for audioserver: this one. With
   * Android's UI gone the answer is Permission.java. */
  JNIEnv *env;
  if ((*java)->AttachCurrentThread(java, &env, NULL) != JNI_OK)
    return NULL;
  char bytes[RATE / 100 * FRAME];
  size_t used = 0;
  AAudioStream *stream = NULL;
  for (;;) {
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    const int ready = poll(&wait, 1, stream ? QUIET_MS : -1);
    if (ready == 0) {
      AAudioStream_close(stream);
      stream = NULL;
      continue;
    }
    const ssize_t size =
        ready > 0 ? read(fd, bytes + used, sizeof(bytes) - used) : -1;
    if (size < 0 && (errno == EINTR || errno == EAGAIN))
      continue;
    if (size <= 0)
      break;
    used += (size_t)size;
    const size_t frames = used / FRAME;
    if (frames == 0)
      continue;
    if (!stream && !(stream = open_stream()))
      sleep(1); /* and what came is lost, so that the guest does not block */
    /* An error is mostly that headphones came or went. The next one is opened
     * on the new device. */
    if (stream &&
        AAudioStream_write(stream, bytes, (int32_t)frames, WRITE_NS) < 0) {
      AAudioStream_close(stream);
      stream = NULL;
    }
    used -= frames * FRAME;
    memmove(bytes, bytes + frames * FRAME, used);
  }
  if (stream)
    AAudioStream_close(stream);
  close(fd);
  (*java)->DetachCurrentThread(java);
  return NULL;
}

bool speaker_start(JavaVM *vm, int pipe_fd) {
  pthread_t thread;
  java = vm;
  fcntl(pipe_fd, F_SETPIPE_SZ, PIPE_BYTES);
  if (pthread_create(&thread, NULL, play, (void *)(intptr_t)pipe_fd) != 0)
    return false;
  pthread_detach(thread);
  return true;
}
