# Devices

What ran on which phone, and what was measured there. Filled in from real runs only. "Seen" means on the
panel by a person, "pixels" means a checked screenshot. The settings that the desktops needed in the guest
are on [Desktops](DESKTOPS.md).

| | Galaxy A16 5G | Galaxy A01 | Galaxy S10 | Galaxy M14 | POCO F6 |
|---|---|---|---|---|---|
| Model | SM-A166P | SM-A015G | Exynos 9820, custom ROM | SM-M145F, Snapdragon 680 | `peridot_in`, Adreno 735 |
| Android, its vendor part | 15, 13 | 12, 12 | 15, 12 | 15 | 16 (`BP2A`), HyperOS 3.0.2 |
| Android is | 64-bit | **32-bit** | 64-bit | 64-bit, kernel 5.15 without user namespaces | 64-bit |
| Kernel display driver | DRM | framebuffer | framebuffer | DRM | |
| Composer service | AIDL composer3 | HIDL 2.1 | HIDL 2.2 | | |
| Android draws at | 1080x2340, 90 Hz | 720x1520, 60 Hz | 1080x2280 on a 1440x3040 panel, 60 Hz | 1080x2400, 90 Hz | |
| `zygone check` | ok | ok | ok | ok | |
| Clawd, Android's UI on | pixels, 89.5 fps | pixels, 59.9 fps; 57.1 fps on 19 Dec with the menu's handle | pixels, 54.5 fps | | |
| Clawd, from a container | ran, 89.5 fps | ran, 59.9 fps | | | |
| Clawd, `--takeover` | seen | seen | seen | seen | |
| XFCE, stock Xwayland, Android's UI on | pixels, touch not tried | | | used by hand, 56 fps | |
| XFCE, stock Xwayland, `--takeover`: touch, scrolling, two fingers, Volume Down | seen | | seen | | |
| Sound during `--takeover`, from PulseAudio | heard, with a YouTube video | | heard | heard, in step with a YouTube video | |
| A container that boots after Android is gone: XFCE, NetworkManager joins Wi-Fi, Docker starts | pixels, used by hand | | pixels, used by hand | | |
| OpenGL in that XFCE, through VirGL | pixels, `virgl (Mali-G57 MC2)` | | | | |
| Plasma 6.3.6, stock KWin, Android's UI on | | | | used by hand, OpenGL on `FD610`, 77 to 85 fps at 90 Hz | |
| Plasma Mobile 6.3.6, `--takeover`: touch, on-screen keyboard, Wi-Fi by NetworkManager, YouTube in Firefox, back to Android | | | | used by hand | |
| Phosh 0.46 (phoc on wlroots 0.18.2), drawn by the GPU, Android's UI on | | | | used by hand | |
| Plasma 6.3.6 on Mali through PanVK and Zink, Android's UI on | used by hand | | used by hand | | |
| Plasma 6.3.6 on Mali, `--takeover` | used by hand, 90 Hz | | | | |
| Zygone's menu: the edge handle (tap, swipe, hold and move), every tab, back to Android | used by hand, turned 90 | | used by hand | pixels, upright and turned | |
| A guest rebooted during `--takeover` comes back after the splash | | | | pixels | |
| XFCE on Xwayland without `-fullscreen`, at the panel's own size | pixels | | | pixels | |
| glxgears on stock Xwayland, Mesa on the CPU, in an unprivileged Ubuntu 24.04 container | | pixels, about 305 fps | | | |
| foot 1.16, a Wayland terminal on its own, in that container | | pixels | | | |
| Without a takeover: volume keys the desktop's, Power through a uinput copy, media volume held at the top and put back on hide | Plasma's volume went 87 to 92 %, seen; Power slept and woke; 6 held at 15, back to 6 | Power through `qpnp_pon`'s copy slept and woke; 0 held at 15, back to 0. Keys in the guest not looked at | | | |
| The menu's More, without a takeover: brightness through Android's display service, and the camera's strip | brightness on Android 15, seen by Ravindu under Plasma. In a takeover with auto-brightness on: the menu's keys and the camera's strip seen by Ravindu; the pipe's 100 and 40 % gave 255 and 14 on `lcd-backlight` | 94 % read from Android's 187; + gave 255, − twice 148 and 87, each also Android's own setting; the camera's 59 lines went to foot and back, seen | | | |
| Sound through PipeWire 1.4.2 (pipe-tunnel, WirePlumber, `pipewire-pulse`) instead of PulseAudio, Plasma without a takeover | a tone from `pw-play` heard; a Volume Down tap moved `phone` from 100 to 95 % with Plasma's popup, seen | | | | |
| Zygone's keyboard under a terminal alone (foot 1.16, xfce4-terminal on GTK's Wayland backend), Android's UI on: opened from More, Shift, Caps Lock, `?123`, the strip's `\|`, Ctrl+C and Ctrl+L, Tab completion, Fn, Hide | | pixels, its touchscreen driven by `sendevent`: `echo $HOME \| wc -c` printed 6, `tput lines` 76 with the keyboard up, in foot | the same in xfce4-terminal, `tput lines` 75 | | |
| The module zip in KernelSU with meta-magic_mount-rs: `zygone` on the PATH after a reboot, `check`, Clawd | | the 64-bit program kept on its 32-bit Android; removed and rebooted: off the PATH, `/data/local/zygone` gone | the 64-bit program kept | | |
| Android 16's SurfaceFlinger with a GPU desktop shown | | | | | rebooted the phone on 1.1.2 or 1.1.3, see `findings.md`; no reboot on 1.1.5, reported by its owner |
| `vkmark` 2025.01 on Wayland through Turnip, with `MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=1`, Android's UI on | | | | | score 7335 on 1.1.5, reported by its owner; the GPU's speed, not frames shown |
| A GPU desktop's picture, 21 Dec | as Android layers, see [stacked pictures](#a-picture-in-layers) | | drawn by its Mali when stacked, else copied by the CPU | shown without a copy | copied: its mapper refused the guest's memory (`validateBufferSize(...) failed: 3`). vkmark inside Plasma scored about 2k against 8k alone, the GPU 27 % busy at a held 900 MHz; changing the resolution changed nothing. Zygone's GPU now draws such memory into pictures of its own; that way was checked on the M14 forced into it, not on the F6 |

## Hidden

Galaxy A16, 19 December 2026, Plasma 6.3.6 on Mali through Zink, Android's UI on, `vkcube` running under KWin,
10 seconds each:

| | KWin | vkcube | Mali busy |
|---|---|---|---|
| shown | 51 % of a core | 5 % | 19 % |
| hidden, after Volume Down held | 0 % | 0 % | 8 %, Android's own UI |
| shown again by `zygone show` | 52 % | 5 % | 20 % |

A program that does not wait for frames goes on while hidden: glxgears on Xwayland on the A01, 310 fps.

## The edges of a curved glass

Galaxy S10, 19 December 2026, 60 seconds of touches along both curved sides and into the corners, read raw from
the touchscreen with Zygone stopped. Its range is 0 to 4095 on both axes. The best touches reached 9 pixels from
the left side and 7 from the right, out of 1080; a typical one on the curve, 16 to 26 pixels in (about 2 mm).
Nothing on a side was dropped. So a finger aimed at the very edge lands about 2 mm in, and a desktop's last 20
pixels are hard to hit there. The A16's flat glass does not show it.

## Half an hour

Galaxy A16, 18 December 2026, `--takeover`, XFCE with a YouTube live stream in Firefox, measured every 30 seconds
for 31 minutes:

| | |
|---|---|
| Sound | there in every measurement after the stream began |
| Zygone's screen process | 139 to 141 MB |
| The container's programs | 1053 MB after 5 minutes, 1262 MB at the end |
| Processor | 45 to 47 C, 56 C while it started |
| Battery | 59 to 54 percent, not charging |
| Crashes | none |

## Dragging a window

Galaxy M14, 18 December 2026, Android's UI on, stock Plasma 6.3.6 at scale 2, drawn by the GPU and shown without a
copy. A finger drags a Dolphin window round in a circle for 6 seconds, twice, with KWin's window snapping off.
Frames as SurfaceFlinger showed them:

| Panel | Frames a second | One refresh apart |
|---|---|---|
| 60 Hz | 59.0 and 59.9 | 99 and 100 percent |
| 90 Hz | 77 to 85 | 84 to 95 percent |
| 90 Hz, the GPU's lowest clock raised by hand from 320 to 1,115 MHz | 81 to 89 | 89 to 99 percent |

The 90 Hz rows are five sessions of one afternoon. The high ends are from the first, the low ends from after two
takeovers and after the Power HAL had been set by hand. Two runs of one session differ by up to 5. Why one M14
session can be far slower than the next, and why a benchmark's score says little here: [Benchmarks](BENCHMARKS.md).

At 90 Hz the GPU sets the pace. KWin waits for the GPU to finish a picture before it starts the next, and the phone
keeps the GPU at its lowest clock at about 60 percent load. From KWin starting a picture to its light: 23 ms, in one
run.

Galaxy A16, 19 December 2026, the same drag on Plasma 6.3.6 drawn by PanVK and Zink, Android's UI on:

| GPU clock | Frames a second | One refresh apart |
|---|---|---|
| MediaTek's governor alone, 390 to 570 MHz | 52 and 54 | not measured |
| fixed at 1,072 MHz by hand | 87 and 85 | not measured |
| Zygone's floor | 84.5 and 86.2 | 93 and 96 percent |

With `--takeover`, Plasma Mobile's home screen dragged in a circle under Zygone's floor: 88.9 fps, 99 percent one
refresh apart. The floor read the old value again within a second of the finger lifting, and after the visit ended.

Galaxy M14, 19 December 2026, Android's UI on, Plasma Mobile's home screen dragged in a circle for 6 seconds:
89.8 fps, every frame one refresh apart. Zygone's floor held `min_clock_mhz` at 1,114 the whole time and wrote back
the 465 that was there 0.6 s after the finger lifted. Its power HAL has no `INTERACTION` boost, so there the floor is
all of it.

Galaxy S10, 21 December 2026, Debian 13, KWin 6.3, a Dolphin window dragged round a circle: 56.6 to 59.9 fps,
94 to 100 percent of frames one refresh apart, before the [stacked pictures](#a-picture-in-layers) change; 57.4
to 59.7 fps and 96 to 100 percent after it.

## A desktop with alpha

KWin 6.6 and later draws its desktop in ARGB8888, on a single black pixel stretched over its window, and sets
no opaque region. Zygone showed only XRGB8888 pictures without a copy. Premultiplied ARGB over black is its own
colour, so Zygone now shows such a desktop as if it were opaque.

Galaxy M14, 21 December 2026, Arch Linux, KWin 6.8.4, lfdevs' Mesa, glmark2 in Plasma, about 32 seconds a run,
sessions alternated:

| | Frames | Zygone's screen process |
|---|---|---|
| Copied | 758 and 763 | 98 percent busy |
| Shown as if opaque | 2,615 and 2,863 | 28 and 29 percent busy |
| Debian 13, KWin 6.3.6 | 2,883 | 18 percent busy |

## A picture in layers

KWin 6.7 and later, nested in Zygone, stacks its picture. A client's buffer goes on an overlay above KWin's own
picture, or on an underlay below it, and KWin's picture then has a hole where the buffer shows. Zygone shows
each picture of such a stack as an Android layer of its own. A layer with alpha goes to Android as RGBA_8888,
drawn by Zygone's GPU from the guest's memory.

Galaxy A16, 21 December 2026, Arch Linux, KWin 6.8.4, Plasma with konsole printing, 8 seconds a phase. Frames
shown:

| | Upright | Turned 90 | Turned back | Zygone's server thread |
|---|---|---|---|---|
| Before: copied after a turn | 237 | 54 | 56 | 98 percent busy after the turn |
| As Android layers | 247 | 251 | 245 | 4 to 7 percent busy |

The GPU was about 7 points busier. Colours were checked on the panel. The A16's MediaTek composer blended the
guest's BGRA_8888 with alpha red and see-through, seen in a video only: screenshots are drawn by SurfaceFlinger's
GPU and looked right. It shows RGBA_8888 with alpha right, as it does Zygone's own cursor. That is why a layer with
alpha goes as RGBA_8888.

Galaxy M14, the same test: 182, 178 and 173 frames, unchanged.

Galaxy S10, 21 December 2026: its gralloc sizes buffers past the guest's dma-buf, so Android takes none of the
guest's pictures. A stack is now drawn by its Mali from the dma-buf, into RGBA_8888 pictures, one layer each. A
single picture stays on the CPU's copy, which beat every way through the GPU there. Arch Linux, KWin 6.8.4,
Plasma with glmark2, 32 seconds, runs alternated, a fresh container each:

| | Frames | Zygone's server thread |
|---|---|---|
| Copied by the CPU | 1,642 and 1,626 | 96 percent busy |
| Drawn by its Mali | 1,807 and 1,818 | 13 percent busy |

## Copied pictures

Clients that send plain pixels, 18 December 2026, 90 Hz. A finger drags a terminal window of XFCE, which runs through
stock Xwayland, round in a circle for 6 seconds, twice.

Galaxy M14, Android's UI on, a window of 817x485 in a circle of 120 pixels, which keeps it on the screen:

| | Into the window's buffer | Into pictures of our own |
|---|---|---|
| Clawd | 36 to 38 fps | 86 fps |
| XFCE, frames a second | 38.7 and 39.2 | 89.8 and 89.6 |
| XFCE, one refresh apart | 1 percent | 100 percent |
| Zygone's thread for one XFCE frame | 25 ms | 6.4 ms |

Of the 22 ms a frame of Clawd took there, 16 went to the kernel cleaning the CPU's cache for the window's buffer.
With pictures of our own that work is gone from the profile, and what is left is the copy.

Galaxy A16, `--takeover`, a window of 1430x818 in a circle of 590 pixels:

| | Into the window's buffer | Into pictures of our own |
|---|---|---|
| Frames a second | 84.1 and 83.6 | 84.5 and 84.4 |
| One refresh apart | 97 and 96 percent | 97 percent |
| Zygone's thread for one frame | 4.7 ms | 3.0 ms |
| Of the panel drawn again each frame | all | 89 percent |

Xwayland needs more than one refresh for about one frame in eleven there, and that is what is missing to 90.
Clawd on the same phone, Android's UI on: 85 to 88 fps either way.

## The guest's Mesa settings, measured

Galaxy M14, with the Mesa and the three variables on [Desktops](DESKTOPS.md#adreno-turnip).

`MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0` makes programs wait for their own GPU work before they hand a picture
to the desktop. Without it KWin showed Firefox's old frames now and then: a frame counter went back 4 times in
400 frames, by up to 9. With it, not once in 2,000 after the page had loaded, for 5 percent fewer frames a second.

`DMD_VA_BO_SYNC=0` switches off a cache flush in that Mesa (seen in its commit 406c855703, `fd6_texture_state`
calling `kgsl_bo_sync_to_gpu`). It is there for the fork's video bridge, which writes into a shared buffer with
the CPU. With it on, the driver flushes a client's whole buffer twice each time the desktop draws a new picture
of that client: 3.6 ms a call on the M14, on KWin's main thread. Plasma Mobile's splash, a client that draws in
0.1 ms, 18 December 2026, Android's UI on, 90 Hz:

| | The client's frames | KWin's time for a frame |
|---|---|---|
| Flush on, the default | 45 to 46 fps, every second refresh | 15.7 ms |
| `DMD_VA_BO_SYNC=0` | 80 and 81 fps | 2.5 ms |

A window dragged by KWin brings no new picture from a client, so the drag numbers above never showed this. Not
tried with the flush off: video through that bridge.

## The guest's GPU is the guest's business

Zygone takes plain pixels and does not care who made them. On the A16, 17 December 2026, in an unprivileged
Debian 13 container with no GPU device inside, under XFCE and a stock Xwayland, `glmark2 -s 900x900`:

| Scene | VirGL, on the phone's Mali | llvmpipe, on the CPU |
|---|---|---|
| build | 86 fps | 94 fps |
| refract | 44 fps | 8 fps |
| terrain | 21 fps | 3 fps |

VirGL's server ran on the Android side and Droidspaces put its socket into the container. Nothing in Zygone was
different between the two.

## Trying a new phone

Two minutes, with a desktop shown and Android's UI on. Each step found a bug on somebody's phone.

1. Press Power, wait a few seconds, press it again. The desktop is back and takes touches.
2. In a root shell, `screencap -p /sdcard/zygone.png`. Android stays up, and the picture's colours are the
   panel's.
3. Open Zygone's menu from the screen's edge and tap a tab or two.
4. Back to Android in the menu's More, then `zygone show`. The desktop comes back as it was.
5. Send `/data/local/zygone/log`. Its line that begins with "the guest's memory" or "this phone" says whether
   a GPU desktop is shown without a copy on this phone.

If Android's UI restarts or the panel goes black, also send what `logcat -b crash -d` prints and the newest file
in `/data/tombstones`.

## Before this repository

The prototype went further on the A16: XFCE with touch and Android's UI stopped, seen.
It also showed Clawd on the S10. See [research](research/README.md).

Not tested anywhere: Android 10 and 11, phones held sideways, the older HIDL lights service, and any phone
that is not a Samsung in our own hands: the POCO F6 above is its owner's.

---

Previous: [Troubleshooting](TROUBLESHOOTING.md) | Next: [Benchmarks](BENCHMARKS.md)
