# What was run on the A16

The test program is `poc/sf-layer/Main.java`. `app_process` starts it as root. It asks
SurfaceFlinger for a fullscreen layer and moves an orange square across it. The jar is 2 KB.

## Results

| Run | Android's UI | Frame rate | Composition | Seen on the panel |
|---|---|---|---|---|
| 1 | running | 90.25 fps | `DEVICE` | **yes** |
| 2 | stopped | 90.34 fps | `DEVICE` | no, black |
| 3 | stopped, brightness written halfway | 90.28 fps | not captured | no, black |
| 4 | stopped, backlight restored | 90.28 fps | not captured | **yes** |

`DEVICE` means the vendor's display hardware shows our buffer directly, with no GPU pass.

> [!WARNING]
> Frame rate and `DEVICE` were the same in the visible run and the black run. Only a person
> looking at the panel can tell if a test passed.

## The black screen, solved

**Cause: the panel loses its backlight level when it is powered off, and nothing sends it again.**

1. Zygote stops and `system_server` dies.
2. SurfaceFlinger notices the window manager died and turns the display off, then on. This is
   `binderDied()` calling `initializeDisplays()` in AOSP.
3. The panel comes back with no backlight level set.
4. On a normal wake, Android's vendor light service writes the level again (`SehLight: lcd : 51`).
   With the UI stopped, nobody asks it to.

The level goes through `/sys/class/leds/lcd-backlight/brightness`. In the kernel that ends in
`lcm_setbacklight_cmdq()`, which sends the panel command `0x51` and its setup bytes.

### The fix

```sh
V=$(cat /sys/class/leds/lcd-backlight/brightness)   # before the UI stops
echo 0  > /sys/class/leds/lcd-backlight/brightness  # after the panel is back on
echo $V > /sys/class/leds/lcd-backlight/brightness
```

The `0` is needed. `leds-mtk.c` skips a write that matches the value it remembers, and it still
remembers the old one.

> [!WARNING]
> `/sys/class/backlight/panel` looks like the right file and is not. Writing to it logs
> `panel_bl_set_brightness: br:128 nit:173`, and the panel stays dark.

### How it was found

The black screen can be made with Android running, by powering the panel off and on through
`SurfaceControl.setDisplayPowerMode` (`poc/panel-cycle/`). No app has to be closed.

| Test, Android running | Seen on the panel |
|---|---|
| Panel off and straight back on | black |
| Panel off for 2.5 s, then on | black |
| Off and on, then `0` and `51` to `lcd-backlight` | **black, then the picture came back** |

Ideas that were wrong: one write to the other backlight file, our layer being at fault, and the
panel needing a longer time off.

## Also learned

- The boot animation plays underneath our layer while the UI is stopped. SurfaceFlinger starts it
  when the window manager dies. The tool has to stop it (`setprop ctl.stop bootanim`), or it shows
  whenever our layer is gone.
- The drawing process ran as uid 1000 in runs 2 and 3. SurfaceFlinger accepts that uid without
  asking `system_server`. Starting it as `graphics` (1003) crashed Java.
- Text drawing crashes, because zygote normally preloads the fonts.
- The droidspaces processes kept their pids through run 2.
- asoft reports that some Samsungs panic about 100 seconds after `system_server` stops, because of
  a software watchdog. The A16 has `/dev/softdog`, but `system_server` did not hold it open.
  Runs here were about 20 seconds, so longer ones are untested.

# The same test on a framebuffer phone

Galaxy S10, 17 December 2026, Android running, the same 2 KB jar with no change.

| | Galaxy A16 | Galaxy S10 |
|---|---|---|
| Display driver | DRM, no `/dev/fb*` | framebuffer `fb0` and `fb1`, no `/dev/dri` |
| Who holds it | the vendor composer | the vendor composer |
| Composer | AIDL `composer3` v1 | HIDL 2.2 |
| Chip, kernel | MediaTek, 5.15 | Exynos 9820, 4.14 |
| System, vendor | Android 15 on 13 | Android 15 on 12 |
| Frame rate | 90.25 fps on 90 Hz | 59.8 fps on 60 Hz |
| Composition | `DEVICE` | `DEVICE` |

The S10 draws Android at 1080x2280 on a 1440x3040 panel. Our layer used 1080x2280, and the display
hardware scaled it.

Clawd also ran there through the Anland pipeline: 4 shared dma-bufs at 1080x2280, 894 frames at
59.8 fps, composition `DEVICE`, with the same binaries as the A16.

Not tested on the S10: touch, XFCE, and stopping Android's UI. It is the home router.

# RAM on the A16

| | XFCE, Android's UI stopped | Android's UI, 80 seconds after it came back |
|---|---|---|
| In use | 1.5 GB | 4.6 GB |
| Available | 5.8 GB | 2.8 GB |
