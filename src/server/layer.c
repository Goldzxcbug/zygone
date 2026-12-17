/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* SurfaceFlinger shows the guest's own memory.
 *
 * Android has no call for that, and its GL and Vulkan drivers do not import
 * foreign dma-bufs. But a buffer is a handle with file descriptors in it, and
 * whoever gets one looks at those. So we let Android allocate one of the same
 * shape, and put the guest's dma-buf into a copy of its handle. */
#include "layer.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "zygone", __VA_ARGS__)
#define FORMAT_BGRA                                                            \
  5 /* HAL_PIXEL_FORMAT_BGRA_8888, the NDK has no name for it */
#define METHOD_CLONE 3 /* of AHardwareBuffer_createFromHandle */
#define MAX_LINES 16384

/* android/surface_control.h is C++ only, whatever it says. */
typedef struct ASurfaceControl ASurfaceControl;
typedef struct ASurfaceTransaction ASurfaceTransaction;
typedef struct ASurfaceTransactionStats ASurfaceTransactionStats;
typedef void (*on_complete)(void *context, ASurfaceTransactionStats *stats);
ASurfaceControl *ASurfaceControl_createFromWindow(ANativeWindow *window,
                                                  const char *name);
ASurfaceTransaction *ASurfaceTransaction_create(void);
void ASurfaceTransaction_delete(ASurfaceTransaction *t);
void ASurfaceTransaction_apply(ASurfaceTransaction *t);
void ASurfaceTransaction_setVisibility(ASurfaceTransaction *t,
                                       ASurfaceControl *layer, int8_t show);
void ASurfaceTransaction_setZOrder(ASurfaceTransaction *t,
                                   ASurfaceControl *layer, int32_t z);
void ASurfaceTransaction_setBufferTransparency(ASurfaceTransaction *t,
                                               ASurfaceControl *layer,
                                               int8_t transparency);
void ASurfaceTransaction_setGeometry(ASurfaceTransaction *t,
                                     ASurfaceControl *layer, const ARect *from,
                                     const ARect *to, int32_t transform);
void ASurfaceTransaction_setBuffer(ASurfaceTransaction *t,
                                   ASurfaceControl *layer,
                                   AHardwareBuffer *buffer, int fence);
void ASurfaceTransaction_setOnComplete(ASurfaceTransaction *t, void *context,
                                       on_complete done);
void ASurfaceTransactionStats_getASurfaceControls(
    ASurfaceTransactionStats *stats, ASurfaceControl ***layers, size_t *count);
void ASurfaceTransactionStats_releaseASurfaceControls(ASurfaceControl **layers);
int ASurfaceTransactionStats_getPreviousReleaseFenceFd(
    ASurfaceTransactionStats *stats, ASurfaceControl *layer);
enum { TRANSPARENT = 0, TRANSLUCENT = 1, OPAQUE = 2 };

/* cutils/native_handle.h */
struct handle {
  int version, fds, ints, data[];
};
static const struct handle *(*get_handle)(const AHardwareBuffer *buffer);
static int (*from_handle)(const AHardwareBuffer_Desc *desc,
                          const struct handle *handle, int32_t method,
                          AHardwareBuffer **out);

/* One panel in this process. */
static ANativeWindow *window;
static ASurfaceControl *picture_layer, *cursor_layer;
static bool picture_shown, cursor_shown;
static int released_write = -1;

/* The GPU's end */

static EGLDisplay display;
static PFNEGLCREATESYNCKHRPROC create_sync;
static PFNEGLDESTROYSYNCKHRPROC destroy_sync;
static PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence;

static bool gpu_init(void) {
  const EGLint want[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                         EGL_OPENGL_ES2_BIT, EGL_NONE},
               size[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE},
               version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
  EGLConfig config;
  EGLint count;
  display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!eglInitialize(display, NULL, NULL) ||
      !eglChooseConfig(display, want, &config, 1, &count) || count < 1)
    return false;
  const EGLSurface surface = eglCreatePbufferSurface(display, config, size);
  const EGLContext context =
      eglCreateContext(display, config, EGL_NO_CONTEXT, version);
  create_sync =
      (PFNEGLCREATESYNCKHRPROC)(void *)eglGetProcAddress("eglCreateSyncKHR");
  destroy_sync =
      (PFNEGLDESTROYSYNCKHRPROC)(void *)eglGetProcAddress("eglDestroySyncKHR");
  dup_fence = (PFNEGLDUPNATIVEFENCEFDANDROIDPROC)(void *)eglGetProcAddress(
      "eglDupNativeFenceFDANDROID");
  return eglMakeCurrent(display, surface, surface, context) && create_sync &&
         destroy_sync && dup_fence;
}

/* A fence for what the guest gave the GPU before now. Not every kernel driver
 * puts one on its buffers (Adreno's kgsl does not), and nested desktops only
 * flush. But the GPU works in order: a job of our own is done when theirs are.
 * -1 if that fails. */
static int gpu_fence(void) {
  glClear(GL_COLOR_BUFFER_BIT);
  const EGLSyncKHR sync =
      create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, NULL);
  if (sync == EGL_NO_SYNC_KHR)
    return -1;
  glFlush();
  const int fence = dup_fence(display, sync);
  destroy_sync(display, sync);
  return fence;
}

static void wait_fence(int fence) {
  struct pollfd ready = {.fd = fence, .events = POLLIN};
  if (fence < 0)
    return;
  poll(&ready, 1, 1000);
  close(fence);
}

static void wait_gpu(struct panel *panel) {
  (void)panel;
  wait_fence(gpu_fence());
}

/* Pictures */

static void forget(struct panel *panel, void *picture) {
  (void)panel;
  AHardwareBuffer_release(picture);
}

/* Android checks that the memory is as large as it expects, and GPU drivers
 * round up. So ours gets as many lines as fit, and show() cuts them off. */
static void *adopt(struct panel *panel, int fd, bool whole, int width,
                   int height, int stride) {
  (void)panel;
  const off_t size = lseek(fd, 0, SEEK_END);
  const off_t lines = size / stride;
  AHardwareBuffer_Desc desc = {.width = (uint32_t)width,
                               .height = (uint32_t)lines,
                               .layers = 1,
                               .format = FORMAT_BGRA,
                               /* To be read by the CPU keeps it linear. */
                               .usage =
                                   AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                                   AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                                   AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN};
  AHardwareBuffer *shell = NULL, *picture = NULL;
  if (!whole || lines < height || lines > MAX_LINES ||
      AHardwareBuffer_allocate(&desc, &shell) != 0)
    return NULL;
  AHardwareBuffer_describe(shell, &desc);
  const struct handle *handle = get_handle(shell);
  int pixels = 0; /* which of its files has them */
  while (handle && pixels < handle->fds &&
         lseek(handle->data[pixels], 0, SEEK_END) != size)
    pixels++;
  if (handle && pixels < handle->fds && desc.stride * 4 == (uint32_t)stride) {
    const size_t bytes =
        sizeof(*handle) + sizeof(int) * (size_t)(handle->fds + handle->ints);
    struct handle *ours = malloc(bytes);
    if (ours) {
      memcpy(ours, handle, bytes);
      ours->data[pixels] = fd;
      if (from_handle(&desc, ours, METHOD_CLONE, &picture) != 0)
        picture = NULL;
      free(ours);
    }
  }
  AHardwareBuffer_release(shell);
  if (!picture)
    LOGE("this phone does not show the guest's memory, so it gets copied");
  return picture;
}

/* On a thread of Android's. The picture before is free once its fence is. */
static void completed(void *context, ASurfaceTransactionStats *stats) {
  (void)context;
  ASurfaceControl **layers = NULL;
  size_t count = 0;
  ASurfaceTransactionStats_getASurfaceControls(stats, &layers, &count);
  for (size_t i = 0; i < count; i++)
    if (layers[i] == picture_layer)
      wait_fence(ASurfaceTransactionStats_getPreviousReleaseFenceFd(
          stats, picture_layer));
  ASurfaceTransactionStats_releaseASurfaceControls(layers);
  const char done = 1;
  if (write(released_write, &done, 1) != 1)
    LOGE("a picture is never given back");
}

/* Behind the picture, for the line next to the camera. */
static bool black(void) {
  ANativeWindow_Buffer buffer;
  if (ANativeWindow_lock(window, &buffer, NULL) != 0)
    return false;
  uint32_t *pixels = buffer.bits;
  for (size_t i = 0; i < (size_t)buffer.stride * (size_t)buffer.height; i++)
    pixels[i] = 0xff000000u;
  return ANativeWindow_unlockAndPost(window) == 0;
}

static bool show(struct panel *panel, void *picture, int x, int y, int width,
                 int height) {
  if (picture && !picture_shown && !black())
    return false;
  ASurfaceTransaction *t = ASurfaceTransaction_create();
  if (picture) {
    const ARect from = {0, 0, width, height},
                to = {x, y + panel->top, x + width, y + panel->top + height};
    ASurfaceTransaction_setGeometry(t, picture_layer, &from, &to, 0);
    ASurfaceTransaction_setBuffer(t, picture_layer, picture, gpu_fence());
  }
  if (picture_shown != (picture != NULL)) {
    ASurfaceTransaction_setZOrder(t, picture_layer, 1);
    ASurfaceTransaction_setBufferTransparency(t, picture_layer, OPAQUE);
  }
  ASurfaceTransaction_setVisibility(t, picture_layer, picture != NULL);
  ASurfaceTransaction_setOnComplete(t, NULL, completed);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  picture_shown = picture != NULL;
  return true;
}

/* The mouse's cursor. Moving it moves the layer, and nothing is drawn. */
static void cursor(struct panel *panel, const uint32_t *pixels, int width,
                   int height, int x, int y) {
  const bool visible = width > 0 && height > 0;
  AHardwareBuffer *buffer = NULL;
  if (!visible && !cursor_shown)
    return;
  ASurfaceTransaction *t = ASurfaceTransaction_create();
  if (visible && pixels) {
    AHardwareBuffer_Desc desc = {
        .width = (uint32_t)width,
        .height = (uint32_t)height,
        .layers = 1,
        .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
        .usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                 AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                 AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN};
    uint32_t *to = NULL;
    if (AHardwareBuffer_allocate(&desc, &buffer) == 0 &&
        AHardwareBuffer_lock(buffer, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1,
                             NULL, (void **)&to) == 0) {
      AHardwareBuffer_describe(buffer, &desc);
      for (int row = 0; row < height; row++)
        memcpy(to + (size_t)row * desc.stride,
               pixels + (size_t)row * (size_t)width, (size_t)width * 4);
      AHardwareBuffer_unlock(buffer, NULL);
      ASurfaceTransaction_setBuffer(t, cursor_layer, buffer, -1);
    }
  }
  if (visible) {
    const ARect from = {0, 0, width, height},
                to = {x, y + panel->top, x + width, y + panel->top + height};
    ASurfaceTransaction_setGeometry(t, cursor_layer, &from, &to, 0);
    ASurfaceTransaction_setBufferTransparency(t, cursor_layer, TRANSLUCENT);
    ASurfaceTransaction_setZOrder(t, cursor_layer, 2);
  }
  ASurfaceTransaction_setVisibility(t, cursor_layer, visible);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  if (buffer)
    AHardwareBuffer_release(buffer); /* SurfaceFlinger has its own hold */
  cursor_shown = visible;
}

void layer_init(struct panel *panel, ANativeWindow *on) {
  window = on;
  if (!gpu_init()) {
    LOGE("no GPU to wait for");
    return;
  }
  panel->wait_gpu = wait_gpu;

  void *library = dlopen("libnativewindow.so", RTLD_NOW);
  if (library) {
    get_handle = (const struct handle *(*)(const AHardwareBuffer *))dlsym(
        library, "AHardwareBuffer_getNativeHandle");
    from_handle =
        (int (*)(const AHardwareBuffer_Desc *, const struct handle *, int32_t,
                 AHardwareBuffer **))dlsym(library,
                                           "AHardwareBuffer_createFromHandle");
  }
  int ends[2];
  if (!get_handle || !from_handle || pipe2(ends, O_CLOEXEC | O_NONBLOCK) < 0)
    return;
  picture_layer = ASurfaceControl_createFromWindow(window, "zygone picture");
  cursor_layer = ASurfaceControl_createFromWindow(window, "zygone cursor");
  if (!picture_layer || !cursor_layer) {
    close(ends[0]);
    close(ends[1]);
    return;
  }
  panel->released_fd = ends[0];
  released_write = ends[1];
  panel->adopt = adopt;
  panel->forget = forget;
  panel->show = show;
  panel->cursor = cursor;
}
