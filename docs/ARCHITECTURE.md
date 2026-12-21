# Architecture

## The path of a picture

```
 guest (container or chroot)          zygone, root                    Screen, system user
 KWin, Xwayland, any client  ----->  /run/zygone/wayland-0  ----->  Wayland server in app_process
                                                                      | copies the changed pixels
                                                                      v
                                 panel <-- vendor composer <-- SurfaceFlinger layer
```

The vendor's composer service owns the display device, whether that is DRM or a framebuffer. SurfaceFlinger
speaks to it in whatever version it has. Zygone stands where an app would, so it needs no code for either.

## Two processes, and two more during a takeover

| Process | Runs as | Does |
|---|---|---|
| `zygone` | root | makes the socket, waits, takes over, grabs the touchscreen, watches Volume Down |
| `zygone.Screen` in `app_process` | system (1000) | the layer, the Wayland server, the backlight |
| the watcher | root | only exists during `--takeover`. Stops the container, empties the network and brings Android back if `zygone` dies |
| the stand-in | system | only exists during `--takeover`. Answers for services that went with Android, so that nobody waits for them |

`zygone` and the screen process share a socket pair (`src/include/control.h`). When one ends, the other does.

None of them may go with the app that started `zygone`, a terminal on the phone or Droidspaces' app. So
`start` and `clawd` first call `leave_app_groups()` (`src/core/proc.c`), before they fork anything:

- **SIGHUP is blocked,** and left out of the visit's `signalfd`. A takeover kills the terminal app, its
  terminal hangs up, and its foreground job would end. Seen on a Pixel 8a. So a closed terminal, or an
  `adb shell` that drops, no longer ends a visit: Ctrl+C, `zygone stop` and Volume Down do. Blocked, not
  ignored: what `zygone` starts, the guest it boots among them, gets the usual hang-ups.
- **`zygone` leaves the app's cgroup,** into `zygone.monitor`, as Droidspaces' monitor does
  (`ds_cgroup_join_monitors()`). Android kills an app by its group when it is swiped away, stopped or
  reclaimed, and a root program the app started is in that group. Where the group is, from AOSP's
  `libprocessgroup`:

  | Android | An app's group |
  |---|---|
  | 10, 11 | cgroup v1: `cpuacct` (`/acct`), or `memory` (`/dev/memcg/apps`) |
  | 12 to 15 | cgroup v2 (`/sys/fs/cgroup/uid_N/pid_M`), and v1 `memory` `apps` on some phones |
  | 16, 17 | cgroup v2, under `/apps` or `/system` |

  So `zygone` joins `/sys/fs/cgroup/zygone.monitor` where there is a v2 root, and then any hierarchy in
  `/proc/self/cgroup` whose path still has an app's `uid_N` in it. On the A16 and the A01 a force-stopped
  app took `zygone` with it before, and not after. No phone with Android 10 or 11 was tried.

## A visit, step by step

1. `start` enters the guest's namespaces as its root, makes the listening socket there with the guest's own
   SELinux label, and gets it back over a socket pair. It stays a small sleeping process.
2. Something connects. `zygone` reads the screen's size and starts the screen process with the socket.
3. The first window with a picture: the server sends `SCREEN_PICTURE`. `zygone` stops Android's UI if asked
   to, grabs the touchscreen, and answers with its descriptor. The layer becomes visible.
4. The visit ends when no window has been there for 2 seconds (10 in a container that `--takeover` booted), on
   `stop`, and in a takeover on Back to Android or Volume Down held. The touchscreen and the UI go back first.
   Then `zygone` waits again. Without a takeover those two hide instead: `CONTROL_HIDE` makes the screen
   process hide its layer, give up the touchscreen and the devices, and ask for no frames, while `zygone` lets
   go of its grab; the guest stays connected. `zygone show` sends `SIGUSR2`, and the visit goes on with a new
   grab and `CONTROL_SHOW`.

While the guest is shown its desktop owns the volume. The volume keys reach it as `KEY_VOLUMEUP` and
`KEY_VOLUMEDOWN` taps on its `wl_keyboard`, which the seat offers even with no keyboard plugged in, and
`CONTROL_PIN` has the screen process set Android's media volume on the speaker to its top step through
`AudioSystem`, and put back what was there on hide and at the end. So the desktop's 100 % is the phone's,
and nothing goes past what Android allows. Without a takeover the keys are taken from Android:
`input_take_keys()` grabs each button device with a volume key, and what else that device carries (on most
phones the power key shares a chip with Volume Down) goes on to Android through a `/dev/uinput` copy with the
same name and ids, so the same key layout. The copy's `phys` is `zygone`, and `input_open()` skips it. No
uinput: the keys stay Android's, and there are two volumes as before. Headphones are not pinned, since
Android's hearing limit for them is in `AudioService`.

The menu's brightness never goes through `zygone`. The screen process sets it itself through Java's
`Screen.brightness()`: with Android's UI up through `IDisplayManager.setBrightness()`, so Android keeps it as its
own setting and its brightness controller does not undo it; during a takeover straight to the panel with
`Backlight.set()`, and the power key's wake uses that level. The menu's percent is on Android's own slider curve
(`BrightnessUtils`' hybrid log-gamma), so 94 percent in the menu is 94 percent in Android's slider. The camera
area is a setting like zoom: `zygone` keeps it in `cutout`, passes it at start, and `CONTROL_CUTOUT` makes
`panel_camera()` give the glass the camera's lines or take them back, followed by the same resize a zoom makes.

Volume Down is followed by 5 seconds in which nobody can connect, so a desktop that restarts itself does not
take the panel right back.

Settings take one of two ways in. `zygone mouse`, `touchpad`, `rotate` and `scale` write their number into a
file in `/data/local/zygone` and send the running `zygone` `SIGUSR1`. A line in the guest's
`/run/zygone/control` is read by the server (`settings.c`), which drops whatever is not exactly a setting and
sends `SCREEN_SETTING`. `zygone` checks the range again and writes the same file. Either way it then sends
the kept settings to the screen process, which applies them at once.

## The server

`src/server/`, about 4,300 lines on libwayland. It offers `wl_compositor` 5, `wl_subcompositor`, `wl_shm`,
`xdg_wm_base` 3, `wl_seat` 7 with touch (and a pointer once a mouse is plugged in or the touchscreen is a touchpad,
`touchpad.c`), one `wl_output` 4, `wp_presentation`, `wl_data_device_manager` 3, and `zwp_linux_dmabuf_v1` 4 on a
phone with a render node.

- Every window gets the whole panel. A desktop is one window.
- A window that draws at a whole scale, up to 8, gets the panel in its own units, and its pixels are the panel's. So a desktop's
  own scale setting works, in whole numbers.
- Copy and paste works between clients (`data.c`): the client whose window has the keyboard is offered the
  selection, and the bytes go through a pipe from one client to the other. Drag and drop does not: each window has
  the whole panel, so a drag has no other client's window to land on, and a desktop drags between its own windows
  itself. A source given to `start_drag` is cancelled at once. A source keeps at most 64 mime types of up to 255
  bytes, and the rest are not offered.
- The mouse's cursor is shown at its own scale, not the window's: a desktop that scales itself draws it for that
  scale already.
- A guest with a GPU may send `linux-dmabuf` buffers, linear ones. What can be seen of a window made of them goes to
  SurfaceFlinger as it is, from the topmost surface that covers the space windows are told to fill (above Zygone's
  keyboard while it is up) up: each surface on a layer of its own, up to `MAX_SHOWN`, all in one transaction, so
  they change on the same refresh, and SurfaceFlinger or the display
  blends them (`direct.c`, and `layer.c` for how). That is how a nested KWin 6.7 and later draws: a client's buffer on
  an underlay or overlay subsurface, and its own picture, with a hole where the underlay shows, above or below it. The
  bottom layer is shown as opaque: our window under it is black, and premultiplied ARGB over black is its own colour.
  A layer that is taken away gets a 1x1 buffer of ours, so the guest's comes back with Android's fence. The mouse
  cursor is then a small layer of its own.
- A layer with alpha goes to Android as RGBA_8888 that our GPU drew from the guest's memory, alpha kept, never as the
  guest's BGRA: the A16's MediaTek composer blends BGRA_8888 with alpha red and see-through on its own planes, and
  RGBA_8888 right, as Android's apps have it (`findings.md`, 21 Dec). DroidDeck does the same. Opaque layers stay the
  guest's own memory. The guest gets a copied buffer back when our GPU is done with it, not when Android is.
- The memory is BGRA, and before Android 16 Android is told so. From 16 it is told the format is gralloc's own
  (0x22): the first Skia of Android 16 ends SurfaceFlinger whenever it draws BGRA with its GPU, and nothing safe
  tells that Skia from a fixed one (`findings.md`, 20 Dec). Who reads the label: Skia takes 0x22 as RGBA; libnativewindow
  passes any label on; the mapper decides. Gralloc5 (Android 15 and 16) skips its format check for 0x22. ARM's Mali
  gralloc compares the label with the format the handle says it was asked for, and Google's build of it compares only
  the memory's format. So where 0x22 is refused, `requested_at()` asks the mapper which of the handle's ints is the
  asked-for format, and that int says 0x22 too. Where nothing passes, the picture is copied.
- Shown that way, at most three of a surface's buffers are out at once: the one on the panel, and two that the panel
  has not given back yet (`MAX_LEAVING`, counted in transactions). A client that has four, as wlroots and Mesa do, keeps one to draw into.
- A picture is shown when the guest's GPU is done with it. Most kernel drivers put a fence on the buffer for that.
  Adreno's does not, so `kgsl.c` asks it for one on the client's own last job, through the client's own open file,
  which root borrows with `pidfd_getfd()`.
- Everything else is drawn by the CPU into one of four pictures of our own, and only where something changed: each
  remembers what it missed while the others were shown (`ring.c`). They are memory that is "written rarely", which
  the phones here do not keep in the CPU's cache. The window's own buffer is cached on the Galaxy M14, and Android
  made it agree with the cache at each lock and each post: 16 of the 22 ms a frame took there.
- Android shows the newest picture it has when a refresh starts, and drops one that came before it in the same
  refresh: given at once, 47 of 1,075 were never seen. Both our layers have backpressure on, the one for our own
  pictures and the one for a guest's shown without a copy (`layer.c`, Android 12 and newer), as Android's own
  windows do, so SurfaceFlinger keeps the later picture for the next refresh. On the Galaxy M14 the guest's layer
  lost 66 to 330 of about 1,700 pictures in 20 seconds without it. Waiting for
  SurfaceFlinger's answer instead cost a refresh now and then, and `ASurfaceTransaction_setOnCommit()`'s answer froze
  it under a screenshot (`findings.md`, 20 Dec).
- A client hears that it may draw its next picture before this one is copied, so both work at the same time.
- The panel gives the pace. One frame goes out for each of its refreshes, and with it the answers that let a client
  draw the next (`server.c`). Android says when a refresh starts (`AChoreographer`, on a thread of its own in
  `android.c`). The first frame of a refresh goes out as it comes: held for the next refresh, a client that needs a
  little more than one refresh would get every second one. If the clock says nothing for 100 ms, frames go on
  without it.
- With no window left, the last picture stays, so a desktop that restarts a part of itself does not flash.

- A turned or scaled panel (`zygone rotate`, `zygone scale`) is made here. `struct panel` keeps the glass as
  it is, and `panel_view()` gives the size the guest sees: the glass turned and divided by the zoom. Windows
  and `wl_output` are told that size, and a finger is turned and divided back in `seat.c`. On a phone each
  layer is shown turned and stretched by SurfaceFlinger (`on_glass()` and the transform in `layer.c`), so no
  picture is turned or scaled by the CPU.

- Zygone's menu (`menu.c`, designed in `docs/research/menu.md`) is two layers of its own above everything: a
  handle on the glass's edge, `panel->button`, and the card it opens, `panel->menu`. They are drawn with
  `draw.c`'s shapes and the splash's font, premultiplied, and moving the handle only moves its layer. `seat.c` gives
  them a finger that goes down on them before the guest or the touchpad sees one, because a guest that turned
  or scaled itself may have broken its own touch (`docs/research/guest-rotation.md`). A key asks for a
  setting the way a line in the control pipe does, and the change comes back the same way. Where the handle
  was put is kept as a setting too.

- Zygone's keyboard (`osk.c`, designed in `docs/research/osk.md`) is a third layer, `panel->keyboard`, docked
  at the bottom below the cursor. Its keys go through `keyboard_key()`, the path a plugged-in keyboard takes,
  so a client reads them with the US keymap it was given. Each finger on it is its own, for a layer key held
  while another finger types. While it is up, `toplevel_configure()` tells windows the height above it and
  the menu's handle stays above it. It is the server's alone: More's row shows it without a round trip
  through `zygone`, and each visit starts with it hidden.

It knows its panel only through `struct panel` (`panel.h`): `android.c` is a SurfaceFlinger layer,
`tests/fake_panel.c` is a file.

## The GPU's clock

A phone's GPU governor goes by load. A desktop whose frame takes a little more than one refresh misses it and
waits for the next, so a slow GPU is only about 60 percent busy, and the governor keeps it slow. Android does not
leave its own apps to that while someone uses the phone: a touch makes `InputDispatcher` ask the power HAL for
`setBoost(INTERACTION)` every 100 ms, which many vendors turn into a floor under the GPU's and the CPU's clocks, and
MediaTek's libgui reports each app frame to its GED governor. Neither reaches a guest. Zygone holds the
touchscreen, and a guest's frames never pass through libgui.

So the screen process says when the guest is in use, a frame or a touch, at most every 100 ms (`active()` in
`android.c`). On a touch it sends the same `setBoost(INTERACTION)` (`Power.java`). `zygone`, which is root, puts a
floor under the GPU's clock in the node the vendor's own boost uses, and writes back what was there 250 ms after the
guest went still or the visit ended (`floor.c`). `zygone check` names the node.

| SoC | Node | Floor |
|---|---|---|
| MediaTek | `/sys/kernel/ged/hal/custom_boost_gpu_freq` | `0`, the fastest step |
| Qualcomm | `/sys/class/kgsl/kgsl-3d0/min_clock_mhz` | `max_clock_mhz` |
| Exynos | `/sys/kernel/gpu/gpu_min_clock` | `gpu_max_clock` |

The floor is the top clock. A lower one would cost less power, and has not been measured.

## Why not

- **Raw DRM or a framebuffer.** Every vendor's driver is different, and Zygone would own the differences.
- **The composer service directly.** It has two interface generations and needs its own buffers, vsync and
  fences. SurfaceFlinger already does all that, and it can stay when the UI goes.
- **SurfaceFlinger from C++.** The symbols are private and change with almost every Android release. The
  Java classes change far less, and the pixels do not pass through them.
- **Anland's protocol.** It is good, and the prototype used it. But every desktop needs a patch for it.
