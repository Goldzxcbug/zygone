/* Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
 * SPDX-License-Identifier: GPL-3.0-or-later */
/* A keyboard. It is always there: the phone's volume keys and Zygone's own
 * keyboard come through it, as does one that is plugged in.
 *
 * shortcut: the layout is always US. A desktop can set its own on top of it.
 * Needs an option once that is not enough. */
#include "internal.h"

#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/memfd.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

/* us.xkb is what `setxkbmap -model pc105 -layout us -print | xkbcomp -xkb -`
 * prints, without its drawing of a keyboard. */
__asm__(".section .rodata\n"
        ".global zygone_keymap, zygone_keymap_end\n"
        "zygone_keymap: .incbin \"src/server/us.xkb\"\n"
        ".byte 0\n"
        "zygone_keymap_end:\n"
        ".previous\n");
extern const char zygone_keymap[], zygone_keymap_end[];

/* The bits of the modifiers in that keymap. */
enum { SHIFT = 1, LOCK = 2, CONTROL = 4, ALT = 8, NUM_LOCK = 16, SUPER = 64 };

static uint32_t modifier(uint32_t key) {
  switch (key) {
  case KEY_LEFTSHIFT:
  case KEY_RIGHTSHIFT:
    return SHIFT;
  case KEY_LEFTCTRL:
  case KEY_RIGHTCTRL:
    return CONTROL;
  case KEY_LEFTALT:
  case KEY_RIGHTALT:
    return ALT;
  case KEY_LEFTMETA:
  case KEY_RIGHTMETA:
    return SUPER;
  default:
    return 0;
  }
}

#define FOR_EACH_KEYBOARD(k, keyboard)                                         \
  wl_resource_for_each(                                                        \
      k, &(keyboard)->resources) if ((keyboard)->focus &&                      \
                                     wl_resource_get_client(k) ==              \
                                         wl_resource_get_client(               \
                                             (keyboard)->focus->resource))

static bool is_down(const struct keyboard *keyboard, uint32_t key) {
  return keyboard->down[key / 32] >> key % 32 & 1;
}

static void send_modifiers(struct server *server,
                           struct wl_resource *resource) {
  const struct keyboard *keyboard = &server->keyboard;
  uint32_t held = 0;
  for (uint32_t key = 0; key < KEYS; key++)
    if (is_down(keyboard, key))
      held |= modifier(key);
  wl_keyboard_send_modifiers(resource, wl_display_next_serial(server->display),
                             held, 0, keyboard->locked, 0);
}

static void send_enter(struct server *server, struct wl_resource *resource) {
  struct wl_array keys;
  wl_array_init(&keys);
  for (uint32_t key = 0; key < KEYS; key++) {
    uint32_t *down = is_down(&server->keyboard, key)
                         ? wl_array_add(&keys, sizeof(*down))
                         : NULL;
    if (down)
      *down = key;
  }
  wl_keyboard_send_enter(resource, wl_display_next_serial(server->display),
                         server->keyboard.focus->resource, &keys);
  wl_array_release(&keys);
  send_modifiers(server, resource);
}

static void focus_gone(struct wl_listener *listener, void *data) {
  (void)data;
  struct keyboard *keyboard = wl_container_of(listener, keyboard, focus_gone);
  wl_list_remove(&keyboard->focus_gone.link);
  keyboard->focus = NULL;
}

/* shortcut: popups never get it. A client that wants keys for its menu sees
 * them on the window, which the toolkits handle. */
void keyboard_focus(struct server *server, struct surface *surface) {
  struct keyboard *keyboard = &server->keyboard;
  struct wl_resource *k;
  if (surface == keyboard->focus)
    return;
  const struct wl_client *had =
      keyboard->focus ? wl_resource_get_client(keyboard->focus->resource)
                      : NULL;
  if (keyboard->focus) {
    const uint32_t serial = wl_display_next_serial(server->display);
    FOR_EACH_KEYBOARD(k, keyboard)
    wl_keyboard_send_leave(k, serial, keyboard->focus->resource);
    wl_list_remove(&keyboard->focus_gone.link);
  }
  keyboard->focus = surface;
  if (surface) {
    wl_signal_add(&surface->destroyed, &keyboard->focus_gone);
    /* Before the enter, says the protocol, and not again for another window of
     * the same client. After a focused window is gone, that client hears it
     * once more, which costs it one offer. */
    if (wl_resource_get_client(surface->resource) != had)
      data_send_selection(server);
    FOR_EACH_KEYBOARD(k, keyboard) send_enter(server, k);
  }
}

void keyboard_key(struct server *server, uint32_t key, bool down) {
  struct keyboard *keyboard = &server->keyboard;
  if (key >= KEYS || is_down(keyboard, key) == down)
    return;
  keyboard->down[key / 32] ^= 1u << key % 32;
  const uint32_t lock = key == KEY_CAPSLOCK  ? LOCK
                        : key == KEY_NUMLOCK ? NUM_LOCK
                                             : 0;
  if (down)
    keyboard->locked ^= lock;
  const uint32_t serial = wl_display_next_serial(server->display);
  struct wl_resource *k;
  FOR_EACH_KEYBOARD(k, keyboard) {
    wl_keyboard_send_key(k, serial, (uint32_t)now_ms(), key,
                         down ? WL_KEYBOARD_KEY_STATE_PRESSED
                              : WL_KEYBOARD_KEY_STATE_RELEASED);
    if (lock || modifier(key))
      send_modifiers(server, k);
  }
}

/* Taps Caps Lock, unless another keyboard has set it so already. */
void keyboard_caps(struct server *server, bool on) {
  if (!!(server->keyboard.locked & LOCK) == on)
    return;
  keyboard_key(server, KEY_CAPSLOCK, true);
  keyboard_key(server, KEY_CAPSLOCK, false);
}

void server_volume(struct server *server, bool up) {
  const uint32_t key = up ? KEY_VOLUMEUP : KEY_VOLUMEDOWN;
  keyboard_key(server, key, true);
  keyboard_key(server, key, false);
}

void keyboard_release_all(struct server *server) {
  for (uint32_t key = 0; key < KEYS; key++)
    keyboard_key(server, key, false);
}

/* wl_keyboard */

/* The keymap in a new file, sealed when it is for more than one client. That
 * seal came with Linux 5.1. -1 if it cannot be. */
static int keymap_file(bool seal) {
  const size_t size = (size_t)(zygone_keymap_end - zygone_keymap);
  /* A syscall, because the libc of Android 10 has no memfd_create(). */
  const int fd = (int)syscall(__NR_memfd_create, "keymap",
                              MFD_CLOEXEC | MFD_ALLOW_SEALING);
  if (fd >= 0 && write(fd, zygone_keymap, size) == (ssize_t)size &&
      (!seal || fcntl(fd, F_ADD_SEALS,
                      F_SEAL_FUTURE_WRITE | F_SEAL_SHRINK | F_SEAL_GROW |
                          F_SEAL_SEAL) == 0))
    return fd;
  if (fd >= 0)
    close(fd);
  return -1;
}

static void release(struct wl_client *client, struct wl_resource *resource) {
  (void)client;
  wl_resource_destroy(resource);
}

static const struct wl_keyboard_interface keyboard_impl = {.release = release};

static void keyboard_gone(struct wl_resource *resource) {
  wl_list_remove(wl_resource_get_link(resource));
}

void keyboard_get(struct wl_client *client, struct wl_resource *seat,
                  uint32_t id) {
  struct server *server = wl_resource_get_user_data(seat);
  struct wl_resource *k = wl_resource_create(client, &wl_keyboard_interface,
                                             wl_resource_get_version(seat), id);
  /* One of its own for each only where a client could write into it: a client
   * that asks and never reads filled the memory with them, 53 KB each. */
  const int shared = server->keyboard.keymap;
  const int fd = !k ? -1 : shared >= 0 ? shared : keymap_file(false);
  if (fd < 0) {
    if (k)
      wl_resource_destroy(k);
    wl_resource_post_no_memory(seat);
    return;
  }
  wl_resource_set_implementation(k, &keyboard_impl, server, keyboard_gone);
  wl_list_insert(&server->keyboard.resources, wl_resource_get_link(k));
  wl_keyboard_send_keymap(k, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd,
                          (uint32_t)(zygone_keymap_end - zygone_keymap));
  if (fd != shared)
    close(fd);
  if (wl_resource_get_version(k) >= WL_KEYBOARD_REPEAT_INFO_SINCE_VERSION)
    wl_keyboard_send_repeat_info(k, 25, 500);
  if (server->keyboard.focus &&
      wl_resource_get_client(server->keyboard.focus->resource) == client)
    send_enter(server, k);
}

void keyboard_init(struct server *server) {
  wl_list_init(&server->keyboard.resources);
  server->keyboard.focus_gone.notify = focus_gone;
  server->keyboard.locked = NUM_LOCK;
  server->keyboard.keymap = keymap_file(true);
}
