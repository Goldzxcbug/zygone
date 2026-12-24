# Sharp scaling

Researched on 22 and 23 December 2026, after a user of a OnePlus Pad wrote that 2x scaling looks very blurry.
Each claim is marked: **read** in the source named, **tested** on the fake panel on a laptop, **seen** on a phone
on 23 December, or **not confirmed**.

> [!TIP]
> **Short version.** Zoom at 200 tells the desktop that the panel has half the pixels each way, and
> SurfaceFlinger stretches the picture. The desktop never hears that it could draw more. One standard protocol
> says it: `wp_fractional_scale_v1`. A nested KWin listens to it from 6.4 on, GTK 4, Qt 6 and foot too.
> Desktops that do not listen look as they do today, and are sharp with their own scale at Zoom 100.

## Why it is blurred

`panel_view()` in `src/server/output.c` divides the glass by the zoom, and `on_glass()` in `src/server/layer.c`
stretches the result back. `wl_output.scale` is always 1, and there was no other word about the scale. **Read.**

## What each guest does

| Guest | `wl_output.scale` | `preferred_buffer_scale` | `wp_fractional_scale_v1` | Its own scale setting |
|---|---|---|---|---|
| KWin 6.3.6, nested | ignores | ignores | ignores | works: a larger picture for the size it was told |
| KWin 6.4.0 to 6.8.4, nested | ignores | ignores | **its display's scale, larger picture, same logical size** | does nothing when nested |
| wlroots 0.18.2, 0.19.0 (sway, labwc) | ignores | ignores | ignores | works, inside the size it was told |
| Weston, main | ignores, binds version 1 | ignores | ignores | works, `--scale` |
| Xwayland 24.1.15, rootful | ignores | ignores | ignores | has none |
| the same with `-hidpi` | only without the fractional protocol | ignores | larger X screen, X programs do not grow by themselves | has none |
| Mutter 50.6 `--devkit` | through its GTK 4 viewer | through it | through it | not looked at |
| GTK 4.22.5 | fallback | fallback | **larger buffer, same logical size** | |
| GTK 3.24 | larger buffer | ignores | ignores | |
| Qt 6.8 | last fallback | fallback | **larger buffer, never below 1** | |
| foot 1.25.0 | last fallback | fallback | **larger buffer** | |

Sources, all **read** unless marked:

- KWin 6.3.6, `src/backends/wayland/wayland_output.cpp`: `setScale(std::ceil(scale()))` at 200, `resize(size *
  scale())` at 356. The backend binds neither protocol.
- KWin 6.4.0 got it in commit `039213c02a2523ef866660ad4d99bb06c6da50da`: "With this commit, KWin automatically
  gets and applies the scale from the host compositor". In 6.8.4, same file: the scale is kept at 112 to 115, and
  taken together with the next size at 470 to 475, so the scale has to be sent before the size. Its own setting
  is left out on purpose at 382 to 384: "intentionally ignored, as it would get overwritten with the fractional
  scale protocol anyways". Touches are read in logical units in `wayland_backend.cpp`
  206 to 226, those of the size it was told.
- wlroots, `backend/wayland/output.c`, 0.19.0 near 1036 to 1075: the size told becomes the mode.
- Weston, `libweston/backend-wayland/wayland.c`: `wl_output` bound at version 1 at 2163, scale 1 at 1299 and 1322.
- Xwayland, `hw/xwayland/xwayland-screen.c` 810 to 826 and `xwayland-window.c` 1052 to 1090, 1230 to 1288.
  **Tested** at Zoom 200 on 1080x2340: a 540x1170 X screen without `-hidpi`, 1080x2340 with it.
- Mutter 50.6, `mdk/mdk-monitor.c` 583 to 627. It has only `src/backends/native`, no nested backend. `--nested`
  was there in 48.0.
- GTK 4.22.5, `gdk/wayland/gdksurface-wayland.c` 698 to 712, 784 to 803, 856. **Tested**, below.
  GTK 3.24, `gdk/wayland/gdkwindow-wayland.c` 777 to 820.
- Qt 6.8, `qwaylandwindow.cpp` 110 to 114 and 1474 to 1480. foot 1.25.0, `wayland.c` 1785, 1980 to 1987, 2340 to 2361.

**KWin from 6.4 on was stuck before this.** It ignores its own scale because it waits for the host's, and Zygone
sent none. So "Zoom 100 and 200 % in KDE" cannot work there, and Zoom was the only way, a blurred one.

## What the others do

- **Anland** (`457a396`): its own backend is patched into the desktop. The screen is made at the phone's own
  pixels with scale 1, `producers/kde/anland_backend/src/backends/anland/anland_backend.cpp` 247 and 1159, so the
  desktop's own scale works and is sharp. Lower resolutions, such as "Screen x 0.5", are stretched:
  `doc/UserManual/anland_settings_guide.md` 342 to 367. **Read.**
- **DroidDeck** (`c6e495c`): always says scale 1, `compositor.c` 2618. It carries a patch for KWin 6.8.4,
  `tools/ubuntu/patches/kwin/0001-respect-nested-desktop-scale.patch`, that turns KDE's own scale on again.
  Zygone carries no patches, and does not need this one. **Read.**
- **Termux:X11** (`7075679`): "scaled" makes a smaller X screen, `LorieView.java` 479 to 484, and stretches it,
  `renderer.cpp` 134: Zygone's blur. The sharp way there is native size with a higher `-dpi`. **Read.**
- **termux-wayland by J-x-Z** (`e917fed`): built on smithay, it announces the output's scale and the fractional
  scale, and keeps the panel's pixels as the mode, `state.rs` 69 and 171 to 197. The same idea as here. **Read.**
- **Project-Chameleon** (`e02fb31`): its README says nothing about scale. **Not confirmed** further.
- **KWin and Mutter as hosts** announce the fractional scale to every client, which is what KWin's own backend
  was written against. **Not confirmed** in their host code, only from KWin's commit above.

## What to announce

Only `wp_fractional_scale_v1`, with `max(100, zoom)`, and the size as today.

- **Why not `wl_output.scale` or `preferred_buffer_scale` too?** Their answer is `set_buffer_scale`, and in Zygone
  that already means "this desktop scales itself, one of its pixels is one of the panel's"
  (`toplevel_configure()` in `shell.c`). A window that obeyed us would look the same as one that scales itself, and
  would be told half the size. Fractional answers keep the buffer scale at 1 and name their size with a viewport.
  The price: a GTK 3 window straight on the socket stays stretched.
- **Below 100** a desktop already draws more pixels than the glass has. It hears 1, and nothing changes.
- **50 to 300 in steps of 25** all come out exact: the protocol rounds half away from zero, and so does
  `on_glass()`. **Tested** at each step, on the fake panel.
- **Touch, mouse, turning, the menu and Zygone's keyboard** use the size told, which stays the same.

## How Zygone does it

`src/server/fractional.c` is the
protocol. Pictures that go to the panel without a copy need nothing else: the viewport's place is mapped to the
glass, one pixel to one.

Pictures the CPU copies do. `lock()` gave pictures of the panel's size, so a sharp client was thrown down and
stretched again. Now they have the glass's size from the first visible window with more pixels than the panel
on, until the zoom changes or a desktop comes that did not ask for the scale. The mouse's cursor is the same.

`GLASS=1` makes the fake panel's image the glass, with the stretch.

| Test, glass 1080x2340 unless said | Result |
|---|---|
| Window that listens, shared memory, Zoom 50 to 300 by 25 | every pixel right |
| The same as a dma-buf without a copy, Zoom 175, and 200 on 2120x3000 | every pixel right |
| Announcement held at 1, Zoom 200 | fails: told 120, not 240 |
| Announced, but copied at the panel's size, Zoom 200 | fails: 1,895,400 of 2,527,200 pixels wrong |
| GTK 4.22.5, Zoom 200 and 175, without the protocol | scale 1, no detail finer than the stretch |
| GTK 4.22.5, Zoom 200 and 175, with it | scale 2 and 1.75, 103,633 and 76,418 pixels of finer detail |
| GTK 4.22.5, Zoom changed from 100 to 200 while it runs | the same picture as started at 200 |
| Xwayland without `-hidpi`, Zoom 200 | stretched as before |
| Xwayland with `-hidpi`, Zoom 200 | sharp, and everything half as large |

## What it costs

- A desktop that listens draws the glass's pixels, as at Zoom 100. At 200 that is four times today's.
- The CPU copy grows the same. What `damage_buffer` names is turned through the viewport, so a blinking cursor
  copies its own place and not the whole glass. KWin 6.4.0 says `damage` instead (`wayland_output.cpp` 291), in
  the logical units of all its displays together (`prePaintPass()` in `compositor.cpp`). Those are the surface's own
  only for a display at 0,0, so then all of it is copied. 6.8.4 says `damage_buffer`.
- `show()` in `layer.c` limited copies to four panels, which at 300 is less than half of the glass. It now
  counts the glass where that is larger.

## On phones

Arch Linux, KWin 6.8.4, Plasma, stock, 23 December. **Seen.** At 200 text has the glass's own detail, started there
or changed live from 100. The steepest edges between neighbouring pixels (99.5th percentile of the grey steps in the
same terminal) went from 85 to 190 on the Galaxy S10 and from 88 to 150 on the Galaxy A16. On the A16 a tap landed
right at 200, and it looked right turned by 90 at 200 and 175. `kscreen-doctor` goes on saying scale 1.

Konsole printing without a pause, 7 seconds each, frames a second:

| | 100 % | 150 % | 200 % |
|---|---|---|---|
| S10, before | 25 | 25 | 25 |
| S10, sharp | 27 | 27 | 27 |
| A16, before | 30 | 34 | 40 |
| A16, sharp | 29 | 32 | 33 |
| S10, made to copy, before | 37 | | 27 |
| S10, made to copy, sharp | 38 | | 38 |
| A16, made to copy, before | 29 | | 49 |
| A16, made to copy, sharp | 29 | | 29 |

"Made to copy" is a test build whose panel refuses every buffer. After 60 lines printed one by one, its screen was the
same as after a full redraw, but for the mouse's cursor. A printing terminal changes nearly all of itself, so these
rows do not show what turning the damage saves.

KWin 6.8.4 leaves at once when Zygone offers no `linux-dmabuf`, with or without this change.

## Known limits

- A window that does not listen, beside one that does, is copied with the nearest pixel. The panel's stretch is
  smoother.
