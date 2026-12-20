/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* SurfaceFlinger shows the guest's own memory.
 *
 * Android has no call for that. But a buffer is a handle with file descriptors
 * in it, and whoever gets one looks at those. So we let Android allocate one of
 * the same shape, and put the guest's dma-buf into a copy of its handle. Where
 * gralloc refuses that copy, our GPU may still take the memory, and draws it
 * into pictures of ours. */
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
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "zygone", __VA_ARGS__)
#define FORMAT_BGRA                                                            \
  5 /* HAL_PIXEL_FORMAT_BGRA_8888, the NDK has no name for it */
/* HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED: gralloc's handle says what it is. */
#define FORMAT_ANY 0x22
#define METHOD_CLONE 3      /* of AHardwareBuffer_createFromHandle */
#define XRGB8888 0x34325258 /* drm_fourcc.h's, the guest's format */
/* Our GPU's pictures of the guest's memory: the one on the panel, the one on
 * its way back, and the next. direct.c shows no more while MAX_LEAVING
 * (internal.h), 2, are on their way back. */
#define TARGETS 3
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
static ASurfaceControl *pixels_layer, *picture_layer, *cursor_layer,
    *menu_layer, *button_layer;
static bool pixels_shown, picture_shown, cursor_shown, menu_shown, button_shown;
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
static PFNEGLWAITSYNCKHRPROC wait_sync;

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

/* What adopt() made of a guest's buffer: Android's buffer of its memory, or
 * else a texture of it, which show() draws into one of ours. */
struct picture {
  AHardwareBuffer *buffer;
  EGLImageKHR image;
  GLuint texture;
};

static void forget(struct panel *panel, void *picture) {
  (void)panel;
  struct picture *p = picture;
  if (p->buffer)
    AHardwareBuffer_release(p->buffer);
  if (p->texture) {
    glDeleteTextures(1, &p->texture);
    destroy_image(display, p->image);
  }
  free(p);
}

/* Android's EGL does not list EGL_EXT_image_dma_buf_import, but passes it on
 * to the driver. The S10's Mali-G76 takes rows of a multiple of 64 bytes, and
 * reads XRGB8888 as it is: red stays red (findings.md, 20 Dec). */
static GLuint imported(int fd, int width, int height, int stride,
                       EGLImageKHR *image) {
  const EGLint memory[] = {EGL_WIDTH,
                           width,
                           EGL_HEIGHT,
                           height,
                           EGL_LINUX_DRM_FOURCC_EXT,
                           XRGB8888,
                           EGL_DMA_BUF_PLANE0_FD_EXT,
                           fd,
                           EGL_DMA_BUF_PLANE0_OFFSET_EXT,
                           0,
                           EGL_DMA_BUF_PLANE0_PITCH_EXT,
                           stride,
                           EGL_NONE};
  while (glGetError() != GL_NO_ERROR)
    ;
  *image = create_image(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, NULL,
                        memory);
  if (*image == EGL_NO_IMAGE_KHR)
    return 0;
  GLuint texture = 0;
  glGenTextures(1, &texture);
  glBindTexture(GL_TEXTURE_EXTERNAL_OES, texture);
  image_texture(GL_TEXTURE_EXTERNAL_OES, *image);
  if (texture && glGetError() == GL_NO_ERROR)
    return texture;
  glDeleteTextures(1, &texture);
  destroy_image(display, *image);
  return 0;
}

static struct target {
  AHardwareBuffer *buffer;
  EGLImageKHR image;
  GLuint texture, framebuffer;
} targets[TARGETS];
static int target_width, target_height, next_target;
static GLuint program;

/* Of the guest's picture's size. Android holds the ones it shows. */
static bool targets_at(int width, int height) {
  const AHardwareBuffer_Desc desc = {
      .width = (uint32_t)width,
      .height = (uint32_t)height,
      .layers = 1,
      .format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM,
      .usage = AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER |
               AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
               AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY};
  if (width == target_width && height == target_height)
    return true;
  target_width = target_height = 0;
  for (int i = 0; i < TARGETS; i++) {
    struct target *t = &targets[i];
    if (t->buffer) {
      glDeleteFramebuffers(1, &t->framebuffer);
      glDeleteTextures(1, &t->texture);
      destroy_image(display, t->image);
      AHardwareBuffer_release(t->buffer);
      *t = (struct target){0};
    }
  }
  for (int i = 0; i < TARGETS; i++) {
    struct target *t = &targets[i];
    if (AHardwareBuffer_allocate(&desc, &t->buffer) != 0) {
      t->buffer = NULL;
      return false;
    }
    t->image = create_image(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                            client_buffer(t->buffer), NULL);
    glGenTextures(1, &t->texture);
    glBindTexture(GL_TEXTURE_2D, t->texture);
    image_texture(GL_TEXTURE_2D, t->image);
    glGenFramebuffers(1, &t->framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, t->framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           t->texture, 0);
    const bool ready =
        glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (!ready)
      return false; /* the next size tries again */
  }
  target_width = width;
  target_height = height;
  return true;
}

static GLuint shader(GLenum type, const char *source) {
  const GLuint made = glCreateShader(type);
  GLint compiled = 0;
  glShaderSource(made, 1, &source, NULL);
  glCompileShader(made);
  glGetShaderiv(made, GL_COMPILE_STATUS, &compiled);
  return compiled ? made : 0;
}

/* The whole picture, row for row: memory's first row is the texture's t = 0,
 * and lands on our picture's first row. */
static bool program_ready(void) {
  if (program)
    return true;
  const GLuint vertex =
      shader(GL_VERTEX_SHADER, "attribute vec2 at; varying vec2 from;\n"
                               "void main() { from = at * 0.5 + 0.5;\n"
                               "  gl_Position = vec4(at, 0.0, 1.0); }");
  const GLuint fragment =
      shader(GL_FRAGMENT_SHADER,
             "#extension GL_OES_EGL_image_external : require\n"
             "precision mediump float; uniform samplerExternalOES guest;\n"
             "varying vec2 from;\n"
             "void main() { gl_FragColor = texture2D(guest, from); }");
  GLint linked = 0;
  if (!vertex || !fragment)
    return false;
  program = glCreateProgram();
  glAttachShader(program, vertex);
  glAttachShader(program, fragment);
  glBindAttribLocation(program, 0, "at");
  glLinkProgram(program);
  glGetProgramiv(program, GL_LINK_STATUS, &linked);
  if (!linked) {
    glDeleteProgram(program);
    program = 0;
  }
  return linked;
}

/* Draws the guest's picture into the next of ours, once the guest's fence is
 * ready, and gives *fence for our drawing instead. NULL, and *fence left alone,
 * if it cannot. */
static AHardwareBuffer *drawn_by_us(const struct picture *picture, int *fence,
                                    int width, int height) {
  static const GLfloat whole[] = {-1, -1, 1, -1, -1, 1, 1, 1};
  if (!targets_at(width, height) || !program_ready())
    return NULL;
  const struct target *t = &targets[next_target];
  next_target = (next_target + 1) % TARGETS;
  if (*fence >= 0) {
    /* The GPU waits for it, not us. The sync takes the fence. */
    const EGLint from[] = {EGL_SYNC_NATIVE_FENCE_FD_ANDROID, *fence, EGL_NONE};
    const EGLSyncKHR sync =
        wait_sync ? create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, from)
                  : EGL_NO_SYNC_KHR;
    if (sync != EGL_NO_SYNC_KHR) {
      wait_sync(display, sync, 0);
      destroy_sync(display, sync);
    } else {
      wait_fence(*fence);
    }
  }
  glBindFramebuffer(GL_FRAMEBUFFER, t->framebuffer);
  glViewport(0, 0, width, height);
  glUseProgram(program);
  glBindTexture(GL_TEXTURE_EXTERNAL_OES, picture->texture);
  glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, whole);
  glEnableVertexAttribArray(0);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  const EGLSyncKHR sync =
      create_sync(display, EGL_SYNC_NATIVE_FENCE_ANDROID, NULL);
  glFlush();
  *fence = sync == EGL_NO_SYNC_KHR ? -1 : dup_fence(display, sync);
  if (sync != EGL_NO_SYNC_KHR)
    destroy_sync(display, sync);
  if (*fence < 0)
    glFinish();
  glBindFramebuffer(GL_FRAMEBUFFER, 0); /* any_fence() clears that one */
  return t->buffer;
}

/* SurfaceFlinger makes a texture of every buffer it gets, as Skia's
 * make_gl_backend_texture() does here, and ends itself when that fails
 * (GaneshBackendTexture.cpp in Android 15). Android's UI would restart with it.
 * So the guest's memory goes there only if this driver takes it the same way.
 * This cannot see what Skia then makes of the buffer's format: see adopt(). */
static bool textures(AHardwareBuffer *picture) {
  const EGLint preserved[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
  while (glGetError() != GL_NO_ERROR)
    ;
  const EGLImageKHR image =
      create_image(display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                   client_buffer(picture), preserved);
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
                               const struct handle *handle, uint32_t format) {
  AHardwareBuffer_Desc desc = *shape;
  desc.format = format;
  AHardwareBuffer *picture = NULL;
  if (from_handle(&desc, handle, METHOD_CLONE, &picture) != 0)
    return NULL;
  if (!textures(picture)) {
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
 * and the GPU the truth. Before Android 16, BGRA_8888 as always. */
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
  unsigned way = 1; /* copied */
  if (handle && pixels < handle->fds && desc.stride * 4 == (uint32_t)stride) {
    const size_t bytes =
        sizeof(*handle) + sizeof(int) * (size_t)(handle->fds + handle->ints);
    struct handle *ours = malloc(bytes);
    if (ours) {
      memcpy(ours, handle, bytes);
      ours->data[pixels] = fd;
      if (android_get_device_api_level() < 36) {
        if ((picture = cloned(&desc, ours, FORMAT_BGRA)))
          way = 2;
      } else if ((picture = cloned(&desc, ours, FORMAT_ANY))) {
        way = 4;
      } else {
        const int at = requested_at(&desc, ours);
        if (at >= 0) {
          ours->data[at] = FORMAT_ANY;
          if ((picture = cloned(&desc, ours, FORMAT_ANY)))
            way = 8;
        }
      }
      free(ours);
    }
  }
  AHardwareBuffer_release(shell);
  EGLImageKHR image = EGL_NO_IMAGE_KHR;
  GLuint texture = 0;
  if (!picture && (texture = imported(fd, width, height, stride, &image)))
    way = 16;
  static unsigned told; /* each way once, not for each of the guest's buffers */
  if (!(told & way)) {
    told |= way;
    if (way == 1)
      LOGE("this phone does not show the guest's memory, so it gets copied");
    else if (way == 2)
      LOGE("the guest's memory is shown as BGRA_8888");
    else if (way == 4)
      LOGE("the guest's memory is shown as gralloc's own format");
    else if (way == 8)
      LOGE("the guest's memory is shown as gralloc's own format, as its handle "
           "says");
    else
      LOGE("the guest's memory is drawn by this phone's GPU, not copied");
  }
  struct picture *made = picture || texture ? malloc(sizeof(*made)) : NULL;
  if (made) {
    *made = (struct picture){picture, image, texture};
    return made;
  }
  if (picture)
    AHardwareBuffer_release(picture);
  if (texture) {
    glDeleteTextures(1, &texture);
    destroy_image(display, image);
  }
  return NULL;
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

static bool show(struct panel *panel, void *picture, int fence, int x, int y,
                 int width, int height) {
  const struct picture *adopted = picture;
  AHardwareBuffer *buffer = adopted ? adopted->buffer : NULL;
  if (picture && !picture_shown && !black())
    return false;
  if (adopted && !buffer &&
      !(buffer = drawn_by_us(adopted, &fence, width, height)))
    return false;
  ASurfaceTransaction *t = ASurfaceTransaction_create();
  if (picture) {
    const ARect from = {0, 0, width, height},
                to = on_glass(panel, x, y, x + width, y + height);
    ASurfaceTransaction_setGeometry(t, picture_layer, &from, &to,
                                    transform(panel));
    ASurfaceTransaction_setBuffer(t, picture_layer, buffer, fence);
  }
  if (picture_shown != (picture != NULL)) {
    ASurfaceTransaction_setZOrder(t, picture_layer, 1);
    ASurfaceTransaction_setBufferTransparency(t, picture_layer, OPAQUE);
  }
  ASurfaceTransaction_setVisibility(t, picture_layer, picture != NULL);
  if (picture && pixels_shown) {
    /* Else what was drawn last shows where this picture is a pixel short. */
    ASurfaceTransaction_setVisibility(t, pixels_layer, false);
    pixels_shown = false;
  }
  ASurfaceTransaction_setOnComplete(t, NULL, completed);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  picture_shown = picture != NULL;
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

/* Android shows the newest picture it has when a refresh starts, and one that
 * came before it in the same refresh is never seen: 47 of 1,075 on the A16.
 * With backpressure on a layer, SurfaceFlinger keeps the later one for the next
 * refresh instead, as for Android's own windows (Android 12 and newer). Not by
 * waiting for an answer of ours: ASurfaceTransaction_setOnCommit()'s froze
 * SurfaceFlinger for good under a screenshot, and the one that comes after the
 * picture was shown came a refresh late now and then (findings.md, 20 Dec). */
static void (*back_pressure)(ASurfaceTransaction *t, ASurfaceControl *layer,
                             bool on);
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
    ASurfaceTransaction_setZOrder(t, pixels_layer, 0);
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

/* A layer of premultiplied pixels above the picture: the mouse's cursor, and
 * the menu above that. Moving it moves the layer, and nothing is drawn. */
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
  /* Only the part on the panel. Given a place past the glass's edge, a turned
   * layer was squeezed onto the glass instead of cut, on the A16: a mouse's
   * cursor stopped short of the bottom of a panel turned 90. */
  const int w = (int)lround(width / density), h = (int)lround(height / density);
  const int x1 = x < 0 ? 0 : x, y1 = y < 0 ? 0 : y,
            x2 = x + w > panel->width ? panel->width : x + w,
            y2 = y + h > panel->height ? panel->height : y + h;
  const bool seen = visible && x1 < x2 && y1 < y2;
  if (seen) {
    const ARect from = {(int)lround((x1 - x) * density),
                        (int)lround((y1 - y) * density),
                        (int)lround((x2 - x) * density),
                        (int)lround((y2 - y) * density)},
                to = on_glass(panel, x1, y1, x2, y2);
    ASurfaceTransaction_setGeometry(t, layer, &from, &to, transform(panel));
    ASurfaceTransaction_setBufferTransparency(t, layer, TRANSLUCENT);
    ASurfaceTransaction_setZOrder(t, layer, z);
  }
  ASurfaceTransaction_setVisibility(t, layer, seen);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  if (buffer)
    AHardwareBuffer_release(buffer); /* SurfaceFlinger has its own hold */
  *shown = visible;
}

static void cursor(struct panel *panel, const uint32_t *pixels, int width,
                   int height, int x, int y) {
  overlay(cursor_layer, &cursor_shown, 2, panel, pixels, width, height, x, y,
          1);
}

static void menu(struct panel *panel, const uint32_t *pixels, int width,
                 int height, int x, int y, double density) {
  overlay(menu_layer, &menu_shown, 3, panel, pixels, width, height, x, y,
          density);
}

static void button(struct panel *panel, const uint32_t *pixels, int width,
                   int height, int x, int y, double density) {
  overlay(button_layer, &button_shown, 4, panel, pixels, width, height, x, y,
          density);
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
  if (menu_layer && button_layer) {
    panel->menu = menu;
    panel->button = button;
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
