/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "speaker.h"

#include "../include/guest_files.h"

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
#define FRAME 4       /* bytes */
#define QUIET_MS 2000 /* then the speaker is let go */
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

static void *play(void *data) {
  const int fd = (int)(intptr_t)data;
  char bytes[RATE / 100 * FRAME];
  size_t used = 0, lost = 0; /* lost: frames since the last try to open one */
  AAudioStream *stream = NULL;
  for (;;) {
    struct pollfd wait = {.fd = fd, .events = POLLIN};
    const int ready = poll(&wait, 1, stream || used ? QUIET_MS : -1);
    if (ready == 0) {
      if (stream)
        AAudioStream_close(stream);
      stream = NULL;
      used = 0; /* part of a frame: it would make noise of all that follows */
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
    /* Without a speaker what came is lost, at the pace it would have played, so
     * that a guest that times its video by the sound goes on. Every second of
     * it another try. */
    if (!stream && lost == 0)
      stream = open_stream();
    if (!stream) {
      usleep((useconds_t)(frames * 1000000 / RATE));
      lost = lost + frames < RATE ? lost + frames : 0;
    } else {
      lost = 0;
    }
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
  return NULL;
}

bool speaker_start(int pipe_fd) {
  pthread_t thread;
  /* Made this small already. Once more for a guest that was there before us: it
   * fails while more than that waits in it. */
  fcntl(pipe_fd, F_SETPIPE_SZ, SPEAKER_PIPE_BYTES);
  if (pthread_create(&thread, NULL, play, (void *)(intptr_t)pipe_fd) != 0)
    return false;
  pthread_detach(thread);
  return true;
}
