/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* SurfaceFlinger shows the guest's own memory.
 *
 * Android has no call for that, and its GL and Vulkan drivers do not import
 * foreign dma-bufs. But a buffer is a handle with file descriptors in it, and
 * whoever gets one looks at those. So we let Android allocate one of the same
 * shape, and put the guest's dma-buf into a copy of its handle. */
#include "layer.h"
#include "ring.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <android/api-level.h>
#include <android/hardware_buffer.h>
#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "zygone", __VA_ARGS__)
#define FORMAT_BGRA                                                            \
  5 /* HAL_PIXEL_FORMAT_BGRA_8888, the NDK has no name for it */
/* HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED: gralloc's handle says what it is. */
#define FORMAT_ANY 0x22
#define FORMAT_RGBX 2  /* AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM */
#define METHOD_CLONE 3 /* of AHardwareBuffer_createFromHandle */
/* As wait_fence(): a GPU that takes longer hangs. */
#define FENCE_NS 1000000000ull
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
static ASurfaceControl *pixels_layer, *cursor_layer, *menu_layer, *button_layer,
    *keyboard_layer;
static bool pixels_shown, cursor_shown, menu_shown, button_shown,
    keyboard_shown;
/* The guest's pictures, bottom first, one layer each: made when a stack first
 * needs that many. */
static ASurfaceControl *picture_layers[MAX_SHOWN];
static AHardwareBuffer *on_layer[MAX_SHOWN]; /* what each was last given */
static int pictures_shown;                   /* layers the last show() used */
/* From the bottom: our own pictures, the guest's, then Zygone's own. */
enum {
  Z_PIXELS,
  Z_PICTURES,
  Z_KEYBOARD = Z_PICTURES + MAX_SHOWN,
  Z_CURSOR,
  Z_MENU,
  Z_BUTTON
};
static const struct panel *the_panel;

/* Where a rectangle of the turned and zoomed picture is on the glass, below the
 * camera's lines. The touchscreen's way back is in seat.c. */
static ARect on_glass(const struct panel *panel, int x1, int y1, int x2,
                      int y2) {
  const double zoom = (panel->zoom > 0 ? panel->zoom : 100) / 100.0;
  const bool side = panel->turn % 180 != 0;
  /* The glass as the picture sees it: turned. */
  const int w = side ? panel->glass.height : panel->glass.width,
            h = side ? panel->glass.width : panel->glass.height,
            top = panel->top;
  x1 = (int)lround(x1 * zoom);
  y1 = (int)lround(y1 * zoom);
  x2 = (int)lround(x2 * zoom);
  y2 = (int)lround(y2 * zoom);
  switch (panel->turn) {
  case 90:
    return (ARect){h - y2, x1 + top, h - y1, x2 + top};
  case 180:
    return (ARect){w - x2, h - y2 + top, w - x1, h - y1 + top};
  case 270:
    return (ARect){y1, w - x2 + top, y2, w - x1 + top};
  default:
    return (ARect){x1, y1 + top, x2, y2 + top};
  }
}

/* Android's transforms (window.h's NATIVE_WINDOW_TRANSFORM_ROT_*), which turn
 * a picture clockwise. */
static int32_t transform(const struct panel *panel) {
  return panel->turn == 90    ? 4
         : panel->turn == 180 ? 3
         : panel->turn == 270 ? 7
                              : 0;
}

/* Puts the part of from that lands on the panel where to says, and hides the
 * layer when none does. Given a place past the glass's edge, a turned layer was
 * squeezed onto the glass instead of cut, on the A16: a mouse's cursor stopped
 * short of the bottom of a panel turned 90. And a rectangle the wrong way round
 * ends this process (CHECK_VALID_RECT in surface_control.cpp). */
static bool place(ASurfaceTransaction *t, ASurfaceControl *layer,
                  const struct panel *panel, struct rect from, struct rect to,
                  int z) {
  const int x1 = to.x1 < 0 ? 0 : to.x1, y1 = to.y1 < 0 ? 0 : to.y1,
            x2 = to.x2 > panel->width ? panel->width : to.x2,
            y2 = to.y2 > panel->height ? panel->height : to.y2;
  const bool seen =
      x1 < x2 && y1 < y2 && from.x1 < from.x2 && from.y1 < from.y2;
  if (seen) {
    const int64_t fw = from.x2 - from.x1, fh = from.y2 - from.y1,
                  tw = (int64_t)to.x2 - to.x1, th = (int64_t)to.y2 - to.y1;
    const ARect cut = {(int)(from.x1 + (x1 - (int64_t)to.x1) * fw / tw),
                       (int)(from.y1 + (y1 - (int64_t)to.y1) * fh / th),
                       (int)(from.x1 + (x2 - (int64_t)to.x1) * fw / tw),
                       (int)(from.y1 + (y2 - (int64_t)to.y1) * fh / th)},
                glass = on_glass(panel, x1, y1, x2, y2);
    ASurfaceTransaction_setGeometry(t, layer, &cut, &glass, transform(panel));
    ASurfaceTransaction_setZOrder(t, layer, z);
  }
  ASurfaceTransaction_setVisibility(t, layer, seen);
  return seen;
}
static int released_write = -1;

/* The GPU's end */

static EGLDisplay display;
static PFNEGLCREATESYNCKHRPROC create_sync;
static PFNEGLDESTROYSYNCKHRPROC destroy_sync;
static PFNEGLDUPNATIVEFENCEFDANDROIDPROC dup_fence;
static PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC client_buffer;
static PFNEGLCREATEIMAGEKHRPROC create_image;
static PFNEGLDESTROYIMAGEKHRPROC destroy_image;
static PFNGLEGLIMAGETARGETTEXTURE2DOESPROC image_texture;
static PFNEGLWAITSYNCKHRPROC wait_sync; /* may be missing */
static PFNEGLCLIENTWAITSYNCKHRPROC client_wait;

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
  client_buffer =
      (PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC)(void *)eglGetProcAddress(
          "eglGetNativeClientBufferANDROID");
  create_image =
      (PFNEGLCREATEIMAGEKHRPROC)(void *)eglGetProcAddress("eglCreateImageKHR");
  destroy_image = (PFNEGLDESTROYIMAGEKHRPROC)(void *)eglGetProcAddress(
      "eglDestroyImageKHR");
  image_texture =
      (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)(void *)eglGetProcAddress(
          "glEGLImageTargetTexture2DOES");
  wait_sync =
      (PFNEGLWAITSYNCKHRPROC)(void *)eglGetProcAddress("eglWaitSyncKHR");
  client_wait = (PFNEGLCLIENTWAITSYNCKHRPROC)(void *)eglGetProcAddress(
      "eglClientWaitSyncKHR");
  return eglMakeCurrent(display, surface, surface, context) && create_sync &&
         destroy_sync && dup_fence;
}

/* A job of our own is mostly done when older ones are. But kgsl takes turns
 * between programs, and on a busy GPU ours overtook KWin's in 125 of 276
 * pictures. So this is only for clients whose own fences nobody can get. */
static int any_fence(struct panel *panel) {
  (void)panel;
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

/* Pictures */

/* The guest's memory as Android takes it. With a texture, Android takes it only
 * as a format whose red and blue are the other way round, and our GPU draws it
 * into a picture of our own instead (adopt()). */
struct picture {
  AHardwareBuffer *buffer;
  uint32_t width, height; /* of buffer */
  EGLImageKHR image;
  GLuint texture;
};

/* A buffer made after one that went can have its address: then show() would
 * think the layer has it already. */
static void gone(const AHardwareBuffer *buffer) {
  for (int i = 0; i < MAX_SHOWN; i++)
    if (on_layer[i] == buffer)
      on_layer[i] = NULL;
}

static void forget(struct panel *panel, void *picture) {
  (void)panel;
  struct picture *p = picture;
  gone(p->buffer);
  if (p->texture) {
    glDeleteTextures(1, &p->texture);
    destroy_image(display, p->image);
  }
  AHardwareBuffer_release(p->buffer);
  free(p);
}

static EGLImageKHR image_of(AHardwareBuffer *buffer) {
  const EGLint preserved[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
  return create_image(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                      client_buffer(buffer), preserved);
}

/* SurfaceFlinger makes a texture of every buffer it gets, as Skia's
 * make_gl_backend_texture() does here, and ends itself when that fails
 * (GaneshBackendTexture.cpp in Android 15). Android's UI would restart with it.
 * So the guest's memory goes there only if this driver takes it the same way.
 * This cannot see what Skia then makes of the buffer's format: see adopt(). */
static bool textures(AHardwareBuffer *picture) {
  while (glGetError() != GL_NO_ERROR)
    ;
  const EGLImageKHR image = image_of(picture);
  if (image == EGL_NO_IMAGE_KHR)
    return false;
  GLuint texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
  image_texture(GL_TEXTURE_EXTERNAL_OES, image);
  const bool made = texture && glGetError() == GL_NO_ERROR;
  glDeleteTextures(1, &texture);
  destroy_image(display, image);
  return made;
}

/* The guest's handle, as format. */
static AHardwareBuffer *cloned(const AHardwareBuffer_Desc *shape,
                               const struct handle *handle, uint32_t format,
                               const char **why) {
  AHardwareBuffer_Desc desc = *shape;
  desc.format = format;
  AHardwareBuffer *picture = NULL;
  if (from_handle(&desc, handle, METHOD_CLONE, &picture) != 0) {
    *why = "the mapper refused the guest's memory in gralloc's handle";
    return NULL;
  }
  if (!textures(picture)) {
    *why = "GLES made no texture of it";
    AHardwareBuffer_release(picture);
    return NULL;
  }
  return picture;
}

/* Which int of this gralloc's handles holds the format it was asked for, or -1.
 * ARM's Mali gralloc as MediaTek ships it lets a handle pass for the format it
 * says it was asked for, while its memory stays as allocated (the mapper's
 * common::validateBufferSize); Google's own build of it does not. The int is
 * found by asking the mapper: of the ints that say BGRA_8888, only that one
 * makes a handle pass as FORMAT_ANY, which every other check refuses for BGRA
 * memory. Its offset differs from one gralloc to another. */
static int requested_at(const AHardwareBuffer_Desc *shape,
                        const struct handle *ours) {
  static int at = -2; /* not looked for yet */
  if (at != -2)
    return at;
  at = -1;
  const size_t bytes =
      sizeof(*ours) + sizeof(int) * (size_t)(ours->fds + ours->ints);
  struct handle *trial = malloc(bytes);
  if (!trial)
    return at;
  AHardwareBuffer_Desc desc = *shape;
  desc.format = FORMAT_ANY;
  for (int i = ours->fds; at < 0 && i < ours->fds + ours->ints; i++) {
    if (ours->data[i] != FORMAT_BGRA)
      continue;
    memcpy(trial, ours, bytes);
    trial->data[i] = FORMAT_ANY;
    AHardwareBuffer *picture = NULL;
    if (from_handle(&desc, trial, METHOD_CLONE, &picture) == 0) {
      AHardwareBuffer_release(picture);
      at = i;
    }
  }
  free(trial);
  return at;
}

/* Android checks that the memory is as large as it expects, and GPU drivers
 * round up. So ours gets as many lines as fit, and show() cuts them off.
 *
 * The guest's XRGB8888 is BGRA_8888 in memory, and that is what the shell is.
 * But Android 16's first Skia (android-16.0.0_r1 and r2) aborts SurfaceFlinger
 * whenever it draws a BGRA_8888 buffer with GL, as for a screenshot
 * (findings.md, 20 Dec), and nothing safe tells that Skia from a fixed one. So
 * from Android 16 the buffer is described as FORMAT_ANY, and where the mapper
 * refuses that, with the handle saying it was asked for FORMAT_ANY too. Skia
 * takes it as RGBA, and the memory's own format in the handle tells the display
 * and the GPU the truth. Where gralloc sizes FORMAT_ANY differently from the
 * shell, RGBX_8888 next. Before Android 16, BGRA_8888 as always. */
static void *adopt(struct panel *panel, int fd, bool whole, int width,
                   int height, int stride) {
  (void)panel;
  const off_t size = lseek(fd, 0, SEEK_END);
  const off_t lines = size / stride;
  /* As wide as the guest's rows, not as its picture: gralloc rounds a row up
   * to its own step, 16 pixels on the A16 and more elsewhere, while the guest's
   * GPU rounded to its own, and 2340 became 2352 against the guest's 2368. A
   * width that already is the guest's row is a whole number of either step.
   * show() cuts the picture to its width. */
  AHardwareBuffer_Desc desc = {.width = (uint32_t)(stride / 4),
                               .height = (uint32_t)lines,
                               .layers = 1,
                               .format = FORMAT_BGRA,
                               /* To be read by the CPU keeps it linear. */
                               .usage =
                                   AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                                   AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                                   AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN};
  AHardwareBuffer *shell = NULL, *picture = NULL;
  /* Why a picture gets copied, said with its numbers: each phone that copies
   * has its own reason, and the log is all a report brings. */
  char why[160] = "";
  const char *refused = NULL;
  if (!whole)
    snprintf(why, sizeof(why), "the picture starts inside its buffer");
  else if (stride % 4 || stride / 4 < width || lines < height ||
           lines > MAX_LINES)
    snprintf(why, sizeof(why), "rows of %d bytes, %lld of them, for %dx%d",
             stride, (long long)lines, width, height);
  else if (AHardwareBuffer_allocate(&desc, &shell) != 0)
    snprintf(why, sizeof(why), "gralloc refused a %ux%u buffer", desc.width,
             desc.height);
  const struct handle *handle = NULL;
  int pixels = 0; /* which of its files has them */
  if (shell) {
    AHardwareBuffer_describe(shell, &desc);
    handle = get_handle(shell);
    while (handle && pixels < handle->fds &&
           lseek(handle->data[pixels], 0, SEEK_END) != size)
      pixels++;
    if (!handle) {
      snprintf(why, sizeof(why), "gralloc's handle could not be read");
    } else if (desc.stride * 4 != (uint32_t)stride) {
      snprintf(why, sizeof(why), "gralloc's rows are %u pixels, the guest's %d",
               desc.stride, stride / 4);
    } else if (pixels == handle->fds) {
      int used = snprintf(why, sizeof(why),
                          "none of the files of gralloc's %ux%u buffer has the "
                          "guest's %lld bytes:",
                          desc.width, desc.height, (long long)size);
      for (int i = 0; i < handle->fds && used < (int)sizeof(why); i++)
        used += snprintf(why + used, sizeof(why) - (size_t)used, " %lld",
                         (long long)lseek(handle->data[i], 0, SEEK_END));
    }
  }
  unsigned way = 1; /* copied */
  if (shell && !why[0]) {
    const size_t bytes =
        sizeof(*handle) + sizeof(int) * (size_t)(handle->fds + handle->ints);
    struct handle *ours = malloc(bytes);
    if (ours) {
      memcpy(ours, handle, bytes);
      ours->data[pixels] = fd;
      if (android_get_device_api_level() < 36) {
        if ((picture = cloned(&desc, ours, FORMAT_BGRA, &refused)))
          way = 2;
      } else if ((picture = cloned(&desc, ours, FORMAT_ANY, &refused))) {
        way = 4;
      } else {
        const int at = requested_at(&desc, ours);
        if (at >= 0) {
          ours->data[at] = FORMAT_ANY;
          if ((picture = cloned(&desc, ours, FORMAT_ANY, &refused)))
            way = 8;
          else
            ours->data[at] = FORMAT_BGRA;
        }
        if (!picture &&
            (picture = cloned(&desc, ours, FORMAT_RGBX, &refused))) {
          /* Qualcomm's gralloc on the POCO F6 takes FORMAT_ANY with
           * COMPOSER_OVERLAY for RGBA_8888 (gr_utils.cpp:1592) and pads that to
           * video alignment (gr_utils.cpp:1253), so it is larger than the shell
           * and validateBufferSize, which compares only sizes, refuses it. RGBX
           * is not padded, and the mapper takes it. But the GPU and the display
           * then read the guest's B, G, R as R, G, B, so it is not shown as it
           * is: our GPU draws it, red and blue swapped back, into a picture of
           * our own (gpu_copy()). */
          way = 16;
        }
      }
      free(ours);
    }
    if (!picture)
      snprintf(why, sizeof(why), "%s", refused ? refused : "out of memory");
  }
  if (shell)
    AHardwareBuffer_release(shell);
  struct picture *made = picture ? calloc(1, sizeof(*made)) : NULL;
  if (made) {
    *made = (struct picture){picture, desc.width, desc.height, NULL, 0};
    if (way == 16) {
      made->image = image_of(picture);
      if (made->image != EGL_NO_IMAGE_KHR) {
        glGenTextures(1, &made->texture);
        glBindTexture(GL_TEXTURE_EXTERNAL_OES, made->texture);
        image_texture(GL_TEXTURE_EXTERNAL_OES, made->image);
      }
      if (!made->texture) {
        if (made->image != EGL_NO_IMAGE_KHR)
          destroy_image(display, made->image);
        free(made);
        made = NULL;
      }
    }
  }
  if (picture && !made) {
    AHardwareBuffer_release(picture);
    snprintf(why, sizeof(why), "%s",
             way == 16 ? "GLES could not draw it" : "out of memory");
    way = 1;
  }
  static unsigned told; /* each way once, not for each of the guest's buffers */
  static char told_why[sizeof(why)]; /* and each new reason for a copy */
  if (way == 1 && strcmp(why, told_why) != 0) {
    snprintf(told_why, sizeof(told_why), "%s", why);
    LOGE("this phone does not show the guest's memory, so it gets copied: %s",
         why);
  } else if (way != 1 && !(told & way)) {
    told |= way;
    if (way == 2)
      LOGE("the guest's memory is shown as BGRA_8888");
    else if (way == 4)
      LOGE("the guest's memory is shown as gralloc's own format");
    else if (way == 16)
      LOGE("the guest's memory is copied by the GPU, as Android takes it only "
           "as RGBX_8888");
    else
      LOGE("the guest's memory is shown as gralloc's own format, as its handle "
           "says");
  }
  return made;
}

/* On a thread of Android's. The picture before is free once its fence is. */
static void completed(void *context, ASurfaceTransactionStats *stats) {
  (void)context;
  ASurfaceControl **layers = NULL;
  size_t count = 0;
  ASurfaceTransactionStats_getASurfaceControls(stats, &layers, &count);
  /* Every layer of show()'s: the guest's pictures, and our own pixels, which
   * it only hides and so has none to give back. */
  for (size_t i = 0; i < count; i++)
    wait_fence(
        ASurfaceTransactionStats_getPreviousReleaseFenceFd(stats, layers[i]));
  ASurfaceTransactionStats_releaseASurfaceControls(layers);
  const char done = 1;
  if (write(released_write, &done, 1) != 1)
    LOGE("a picture is never given back");
}

/* Behind the pictures, for the line next to the camera and for where a
 * picture ends a pixel short. Once: the window keeps it. */
static bool black(void) {
  static bool done;
  ANativeWindow_Buffer buffer;
  if (done)
    return true;
  if (ANativeWindow_lock(window, &buffer, NULL) != 0)
    return false;
  uint32_t *pixels = buffer.bits;
  for (size_t i = 0; i < (size_t)buffer.stride * (size_t)buffer.height; i++)
    pixels[i] = 0xff000000u;
  return done = ANativeWindow_unlockAndPost(window) == 0;
}

/* Android shows the newest picture it has when a refresh starts, and one that
 * came before it in the same refresh is never seen: 47 of 1,075 on the A16.
 * With backpressure on a layer, SurfaceFlinger keeps the later one for the next
 * refresh instead, as for Android's own windows (Android 12 and newer). Both
 * layers: our own pictures and the guest's, shown without a copy. Not by
 * waiting for an answer of ours: ASurfaceTransaction_setOnCommit()'s froze
 * SurfaceFlinger for good under a screenshot, and the one that comes after the
 * picture was shown came a refresh late now and then (findings.md, 20 Dec). */
static void (*back_pressure)(ASurfaceTransaction *t, ASurfaceControl *layer,
                             bool on);

/* Pictures our GPU draws, for guest memory Android takes only with red and
 * blue the other way round. Three: the one shown and the two that direct.c
 * lets SurfaceFlinger read still (MAX_LEAVING), so the next one is free once
 * released_fd said so. */
#define COPIES 3
static struct {
  AHardwareBuffer *buffer;
  EGLImageKHR image;
  GLuint texture, framebuffer;
} copies[COPIES];
static int copies_width, copies_height, next_copy;
static GLuint copy_program;
static GLint copy_scale, copy_swap;
static int copy_ready; /* 0 not tried, 1 ready, -1 broken for good */

static GLuint shader(GLenum kind, const char *source) {
  const GLuint made = glCreateShader(kind);
  glShaderSource(made, 1, &source, NULL);
  glCompileShader(made);
  return made;
}

/* Which way round this GPU reads memory that Android was told is RGBX while
 * its handle says BGRA: by the RGBX it was told, as the M14's Adreno did in
 * Android 16, or by the handle. Asked once, with a red picture of our own
 * drawn as copies are. 1: red and blue need swapping back, 0: not, -1: no
 * answer. */
static int swaps_red(void) {
  AHardwareBuffer_Desc desc = {.width = 16,
                               .height = 16,
                               .layers = 1,
                               .format = FORMAT_BGRA,
                               .usage =
                                   AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                                   AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                                   AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN};
  AHardwareBuffer *red = NULL, *told = NULL;
  uint32_t *pixels = NULL;
  int answer = -1;
  if (AHardwareBuffer_allocate(&desc, &red) != 0)
    return -1;
  AHardwareBuffer_describe(red, &desc);
  if (AHardwareBuffer_lock(red, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, NULL,
                           (void **)&pixels) == 0) {
    for (size_t i = 0; i < (size_t)desc.stride * desc.height; i++)
      pixels[i] = 0xffff0000u; /* B 0, G 0, R 255, A 255 in memory */
    AHardwareBuffer_unlock(red, NULL);
    desc.format = FORMAT_RGBX;
    const struct handle *handle = get_handle(red);
    if (handle && from_handle(&desc, handle, METHOD_CLONE, &told) == 0) {
      const EGLImageKHR image = image_of(told);
      GLuint texture = 0, target = 0, framebuffer = 0;
      GLubyte seen[4] = {0};
      glGenTextures(1, &texture);
      glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
      image_texture(GL_TEXTURE_EXTERNAL_OES, image);
      glGenTextures(1, &target);
      glBindTexture(GL_TEXTURE_2D, target);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA,
                   GL_UNSIGNED_BYTE, NULL);
      glGenFramebuffers(1, &framebuffer);
      glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                             GL_TEXTURE_2D, target, 0);
      glViewport(0, 0, 1, 1);
      glUniform2f(copy_scale, 1, 1);
      glUniform1f(copy_swap, 0);
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
      glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
      glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, seen);
      if (image != EGL_NO_IMAGE_KHR && seen[0] > 192 && seen[2] < 64)
        answer = 0;
      else if (image != EGL_NO_IMAGE_KHR && seen[2] > 192 && seen[0] < 64)
        answer = 1;
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      glDeleteFramebuffers(1, &framebuffer);
      glDeleteTextures(1, &target);
      glDeleteTextures(1, &texture);
      if (image != EGL_NO_IMAGE_KHR)
        destroy_image(display, image);
      AHardwareBuffer_release(told);
    }
  }
  AHardwareBuffer_release(red);
  return answer;
}

static bool copy_init(void) {
  static const char *const vertex = "attribute vec2 at;\n"
                                    "uniform vec2 scale;\n"
                                    "varying highp vec2 from;\n"
                                    "void main() {\n"
                                    "  from = (at + 1.0) * 0.5 * scale;\n"
                                    "  gl_Position = vec4(at, 0.0, 1.0);\n"
                                    "}\n";
  /* highp: at mediump, 16 bits, a picture of 2,400 rows has none to spare. */
  static const char *const fragment =
      "#extension GL_OES_EGL_image_external : require\n"
      "precision highp float;\n"
      "uniform samplerExternalOES picture;\n"
      "uniform float swap;\n"
      "varying highp vec2 from;\n"
      "void main() {\n"
      "  vec3 c = texture2D(picture, from).rgb;\n"
      "  gl_FragColor = vec4(mix(c, c.bgr, swap), 1.0);\n"
      "}\n";
  static const GLfloat corners[] = {-1, -1, 1, -1, -1, 1, 1, 1};
  GLint linked = 0;
  const GLuint shaders[] = {shader(GL_VERTEX_SHADER, vertex),
                            shader(GL_FRAGMENT_SHADER, fragment)};
  copy_program = glCreateProgram();
  for (int i = 0; i < 2; i++)
    glAttachShader(copy_program, shaders[i]);
  glBindAttribLocation(copy_program, 0, "at");
  glLinkProgram(copy_program);
  for (int i = 0; i < 2; i++)
    glDeleteShader(shaders[i]); /* the program keeps what it needs */
  glGetProgramiv(copy_program, GL_LINK_STATUS, &linked);
  if (!linked) {
    LOGE("the GPU copy's shaders do not build");
    return false;
  }
  glUseProgram(copy_program);
  copy_scale = glGetUniformLocation(copy_program, "scale");
  copy_swap = glGetUniformLocation(copy_program, "swap");
  glUniform1i(glGetUniformLocation(copy_program, "picture"), 0);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, corners);
  glEnableVertexAttribArray(0);
  const int swaps = swaps_red();
  if (swaps < 0) {
    LOGE("the GPU copy cannot tell which way round red and blue come");
    return false;
  }
  glUniform1f(copy_swap, (GLfloat)swaps);
  LOGE("the GPU reads RGBX_8888 by %s", swaps ? "that name: red and blue are "
                                                "swapped back"
                                              : "its handle: as it is");
  return true;
}

/* Our pictures at the guest's size, made again when that changes. */
static bool copies_at(int width, int height) {
  if (width == copies_width && height == copies_height)
    return true;
  for (int i = 0; i < COPIES; i++) {
    if (!copies[i].buffer)
      continue;
    glDeleteFramebuffers(1, &copies[i].framebuffer);
    glDeleteTextures(1, &copies[i].texture);
    destroy_image(display, copies[i].image);
    gone(copies[i].buffer);
    AHardwareBuffer_release(copies[i].buffer);
    copies[i].buffer = NULL;
  }
  copies_width = copies_height = 0;
  const AHardwareBuffer_Desc desc = {
      .width = (uint32_t)width,
      .height = (uint32_t)height,
      .layers = 1,
      .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
      .usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
               AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER |
               AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY};
  for (int i = 0; i < COPIES; i++) {
    if (AHardwareBuffer_allocate(&desc, &copies[i].buffer) != 0) {
      copies[i].buffer = NULL;
      return false;
    }
    copies[i].image = image_of(copies[i].buffer);
    glGenTextures(1, &copies[i].texture);
    glBindTexture(GL_TEXTURE_2D, copies[i].texture);
    image_texture(GL_TEXTURE_2D, copies[i].image);
    glGenFramebuffers(1, &copies[i].framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, copies[i].framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           copies[i].texture, 0);
    if (copies[i].image == EGL_NO_IMAGE_KHR ||
        glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
      LOGE("the GPU cannot draw into a picture of ours");
      return false;
    }
  }
  copies_width = width;
  copies_height = height;
  return true;
}

/* Draws width x height of the picture into the next of ours, after fence.
 * Returns that one, with *fence set to when it is drawn, or NULL with the
 * fence left alone. */
static AHardwareBuffer *gpu_copy(const struct picture *p, int width, int height,
                                 int *fence) {
  if (!copy_ready)
    copy_ready = copy_init() ? 1 : -1;
  /* Tried once at each size, not each frame: a turn tries again. */
  static int failed_width, failed_height;
  if (copy_ready < 0 || (width == failed_width && height == failed_height))
    return NULL;
  if (!copies_at(width, height)) {
    failed_width = width;
    failed_height = height;
    LOGE("the GPU copy stops at %dx%d: our pictures could not be made, so the "
         "guest's memory gets copied by the CPU",
         width, height);
    return NULL;
  }
  /* The guest's GPU may still be drawing it: ours waits, the CPU does not. */
  const EGLint attributes[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, *fence,
                               EGL_NONE};
  const EGLSyncKHR guest =
      *fence >= 0 && wait_sync && client_wait
          ? create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, attributes)
          : EGL_NO_SYNC_KHR;
  if (guest != EGL_NO_SYNC_KHR) { /* it owns the fence now */
    static bool said;
    if (wait_sync(display, guest, 0) != EGL_TRUE) {
      if (!said)
        LOGE("our GPU cannot wait for the guest's: the CPU waits for it");
      said = true;
      client_wait(display, guest, 0, FENCE_NS);
    }
    destroy_sync(display, guest);
  } else {
    wait_fence(*fence);
  }
  const int at = next_copy;
  next_copy = (next_copy + 1) % COPIES;
  glBindFramebuffer(GL_FRAMEBUFFER, copies[at].framebuffer);
  glViewport(0, 0, width, height);
  glUseProgram(copy_program);
  glUniform2f(copy_scale, (GLfloat)width / (GLfloat)p->width,
              (GLfloat)height / (GLfloat)p->height);
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_EXTERNAL_OES, p->texture);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  const EGLSyncKHR done =
      create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, NULL);
  glFlush();
  *fence = done != EGL_NO_SYNC_KHR ? dup_fence(display, done) : -1;
  if (done != EGL_NO_SYNC_KHR)
    destroy_sync(display, done);
  if (*fence < 0)
    glFinish(); /* no fence to hand over: it is drawn before it goes */
  glBindFramebuffer(GL_FRAMEBUFFER, 0);
  return copies[at].buffer;
}

static bool show(struct panel *panel, const struct shown *stack, int count) {
  if (count && !pictures_shown && !black())
    return false;
  for (int i = 0; i < count; i++) {
    const struct picture *p = stack[i].picture;
    /* shortcut: the GPU copies one whole picture, so a stack with one that
     * Android takes only as RGBX is copied by the CPU, until our GPU blends
     * stacks. */
    if (p->texture && (count > 1 || stack[i].from.x1 || stack[i].from.y1)) {
      static bool said;
      if (!said)
        LOGE("a stack with a picture Android takes only as RGBX_8888 is copied "
             "by the CPU: our GPU copies one whole picture only");
      said = true;
      return false;
    }
    if (!picture_layers[i]) {
      char name[32];
      snprintf(name, sizeof(name), "zygone picture %d", i + 1);
      if (!(picture_layers[i] = ASurfaceControl_createFromWindow(window, name)))
        return false;
    }
  }
  AHardwareBuffer *buffers[MAX_SHOWN];
  int fences[MAX_SHOWN];
  for (int i = 0; i < count; i++) {
    const struct picture *p = stack[i].picture;
    buffers[i] = p->buffer;
    fences[i] = stack[i].fence;
    if (p->texture && !(buffers[i] = gpu_copy(p, stack[i].from.x2,
                                              stack[i].from.y2, &fences[i])))
      return false;
  }
  ASurfaceTransaction *t = ASurfaceTransaction_create();
  for (int i = 0; i < count; i++) {
    ASurfaceControl *layer = picture_layers[i];
    if (buffers[i] != on_layer[i]) {
      ASurfaceTransaction_setBuffer(t, layer, buffers[i], fences[i]);
      on_layer[i] = buffers[i];
    } else if (fences[i] >= 0) {
      close(fences[i]);
    }
    place(t, layer, panel, stack[i].from, stack[i].to, Z_PICTURES + i);
    ASurfaceTransaction_setBufferTransparency(
        t, layer, stack[i].opaque ? OPAQUE : TRANSLUCENT);
    if (back_pressure)
      back_pressure(t, layer, true);
  }
  for (int i = count; i < pictures_shown; i++) {
    ASurfaceTransaction_setVisibility(t, picture_layers[i], false);
    on_layer[i] = NULL;
  }
  if (count && pixels_shown) {
    /* Else what was drawn last shows where a picture is a pixel short. */
    ASurfaceTransaction_setVisibility(t, pixels_layer, false);
    pixels_shown = false;
  }
  ASurfaceTransaction_setOnComplete(t, NULL, completed);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  pictures_shown = count;
  return true;
}

/* What is drawn here goes into memory of our own, not into the window's.
 * Android makes the window's agree with the CPU's cache at each lock and each
 * post, all of it, for every device that reads it: on the Galaxy M14 that was
 * 16 ms of the 22 a frame took. Memory that is "written rarely" is not cached
 * at all there, and we never read it. */
static struct ring ring;
static AHardwareBuffer *own[RING_SIZE];
static pthread_mutex_t ring_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ring_freed = PTHREAD_COND_INITIALIZER;
static int drawn = -1;
static int own_stride;

static uint32_t *lock(struct panel *panel, struct rect *damage, int *stride) {
  (void)panel;
  struct timespec until;
  clock_gettime(CLOCK_REALTIME, &until);
  until.tv_sec++;
  pthread_mutex_lock(&ring_mutex);
  while ((drawn = ring_take(&ring, damage)) < 0)
    if (pthread_cond_timedwait(&ring_freed, &ring_mutex, &until) != 0)
      break;
  pthread_mutex_unlock(&ring_mutex);
  if (drawn < 0) {
    LOGE("the panel gives none of our pictures back");
    return NULL;
  }
  const ARect area = {damage->x1, damage->y1, damage->x2, damage->y2};
  void *pixels = NULL;
  if (AHardwareBuffer_lock(own[drawn], AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY,
                           -1, &area, &pixels) != 0) {
    LOGE("cannot draw into our own picture");
    return NULL;
  }
  *stride = own_stride;
  return pixels;
}

static int given = -1; /* the last one Android got */

/* On a thread of Android's. context is the picture that was shown before. */
static void posted_done(void *context, ASurfaceTransactionStats *stats) {
  const int before = (int)(intptr_t)context;
  wait_fence(
      ASurfaceTransactionStats_getPreviousReleaseFenceFd(stats, pixels_layer));
  if (before < 0)
    return;
  pthread_mutex_lock(&ring_mutex);
  ring_back(&ring, before);
  pthread_cond_signal(&ring_freed);
  pthread_mutex_unlock(&ring_mutex);
}

/* Without the mutex: this talks to Android. */
static void give(int which, int before, const struct panel *first) {
  ASurfaceTransaction *t = ASurfaceTransaction_create();
  ASurfaceTransaction_setBuffer(t, pixels_layer, own[which], -1);
  /* Every time: the panel may have turned since the last one. */
  const ARect from = {0, 0, the_panel->width, the_panel->height},
              to = on_glass(the_panel, 0, 0, the_panel->width,
                            the_panel->height);
  ASurfaceTransaction_setGeometry(t, pixels_layer, &from, &to,
                                  transform(the_panel));
  if (first) {
    ASurfaceTransaction_setZOrder(t, pixels_layer, Z_PIXELS);
    ASurfaceTransaction_setBufferTransparency(t, pixels_layer, OPAQUE);
    ASurfaceTransaction_setVisibility(t, pixels_layer, true);
    if (back_pressure)
      back_pressure(t, pixels_layer, true);
  }
  ASurfaceTransaction_setOnComplete(t, (void *)(intptr_t)before, posted_done);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
}

static void post(struct panel *panel) {
  AHardwareBuffer_unlock(own[drawn], NULL);
  if (!pixels_shown && !black())
    LOGE("the line next to the camera is not black");
  pthread_mutex_lock(&ring_mutex);
  const int before = given;
  given = drawn;
  pthread_mutex_unlock(&ring_mutex);
  give(drawn, before, pixels_shown ? NULL : panel);
  pixels_shown = true;
}

static bool own_init(struct panel *panel) {
  AHardwareBuffer_Desc desc = {.width = (uint32_t)panel->width,
                               .height = (uint32_t)panel->height,
                               .layers = 1,
                               .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
                               .usage =
                                   AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                                   AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                                   AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY};
  for (int i = 0; i < RING_SIZE; i++)
    if (AHardwareBuffer_allocate(&desc, &own[i]) != 0)
      return false;
  AHardwareBuffer_describe(own[0], &desc);
  own_stride = (int)desc.stride;
  ring_init(&ring, (struct rect){0, 0, panel->width, panel->height});
  return true;
}

/* A layer of premultiplied pixels above the picture: Zygone's keyboard, the
 * mouse's cursor above it, and the menu above that. Moving it moves the layer,
 * and nothing is drawn. */
static void overlay(ASurfaceControl *layer, bool *shown, int z,
                    struct panel *panel, const uint32_t *pixels, int width,
                    int height, int x, int y, double density) {
  const bool visible = width > 0 && height > 0;
  AHardwareBuffer *buffer = NULL;
  if (!visible && !*shown)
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
      ASurfaceTransaction_setBuffer(t, layer, buffer, -1);
    }
  }
  const int w = (int)lround(width / density), h = (int)lround(height / density);
  if (visible && place(t, layer, panel, (struct rect){0, 0, width, height},
                       (struct rect){x, y, x + w, y + h}, z))
    ASurfaceTransaction_setBufferTransparency(t, layer, TRANSLUCENT);
  else
    ASurfaceTransaction_setVisibility(t, layer, false);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  if (buffer)
    AHardwareBuffer_release(buffer); /* SurfaceFlinger has its own hold */
  *shown = visible;
}

static void cursor(struct panel *panel, const uint32_t *pixels, int width,
                   int height, int x, int y) {
  overlay(cursor_layer, &cursor_shown, Z_CURSOR, panel, pixels, width, height,
          x, y, 1);
}

static void menu(struct panel *panel, const uint32_t *pixels, int width,
                 int height, int x, int y, double density) {
  overlay(menu_layer, &menu_shown, Z_MENU, panel, pixels, width, height, x, y,
          density);
}

static void button(struct panel *panel, const uint32_t *pixels, int width,
                   int height, int x, int y, double density) {
  overlay(button_layer, &button_shown, Z_BUTTON, panel, pixels, width, height,
          x, y, density);
}

static void keyboard(struct panel *panel, const uint32_t *pixels, int width,
                     int height, int x, int y, double density) {
  overlay(keyboard_layer, &keyboard_shown, Z_KEYBOARD, panel, pixels, width,
          height, x, y, density);
}

void layer_view(struct panel *panel, int turn, int zoom) {
  panel_view(panel, turn, zoom);
  if (panel->lock != lock)
    return; /* drawing into the window's own pictures, which do not turn */
  /* Our own pictures have the turned size. Android holds the ones it shows. */
  pthread_mutex_lock(&ring_mutex);
  for (int i = 0; i < RING_SIZE; i++)
    AHardwareBuffer_release(own[i]);
  given = -1;
  if (!own_init(panel))
    LOGE("no pictures of our own at the new size");
  pthread_cond_broadcast(&ring_freed);
  pthread_mutex_unlock(&ring_mutex);
}

void layer_init(struct panel *panel, ANativeWindow *on) {
  window = on;
  the_panel = panel;
  pixels_layer = ASurfaceControl_createFromWindow(window, "zygone pixels");
  void *android = dlopen("libandroid.so", RTLD_NOW);
  if (android)
    back_pressure =
        (void (*)(ASurfaceTransaction *, ASurfaceControl *, bool))dlsym(
            android, "ASurfaceTransaction_setEnableBackPressure");
  if (!back_pressure)
    LOGE("no backpressure before Android 12: a picture is lost now and then");
  if (pixels_layer && own_init(panel)) {
    panel->lock = lock;
    panel->post = post;
  } else {
    LOGE("no pictures of our own: drawing into the window's");
  }
  menu_layer = ASurfaceControl_createFromWindow(window, "zygone menu");
  button_layer = ASurfaceControl_createFromWindow(window, "zygone button");
  keyboard_layer = ASurfaceControl_createFromWindow(window, "zygone keyboard");
  if (menu_layer && button_layer && keyboard_layer) {
    panel->menu = menu;
    panel->button = button;
    panel->keyboard = keyboard;
  }
  if (!panel->gpu)
    return;
  if (!gpu_init()) {
    LOGE("no GPU to wait for");
    return;
  }
  panel->any_fence = any_fence;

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
  if (!get_handle || !from_handle || !client_buffer || !create_image ||
      !destroy_image || !image_texture ||
      pipe2(ends, O_CLOEXEC | O_NONBLOCK) < 0)
    return;
  picture_layers[0] =
      ASurfaceControl_createFromWindow(window, "zygone picture");
  cursor_layer = ASurfaceControl_createFromWindow(window, "zygone cursor");
  if (!picture_layers[0] || !cursor_layer) {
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
