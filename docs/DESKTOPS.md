# Desktops

How to put a desktop from a Droidspaces container on Zygone's screen, so that it starts by itself each time
Zygone does. [Getting started](INSTALL.md) comes before this page. Which desktop ran on which phone is in
[Devices](DEVICES.md).

Zygone carries no desktop and no patch for one. The setup is a bind mount in the container's settings, a few
files in its `/etc/systemd/system`, and one command.

## What the guest gets

Once the container [has the screen](#give-the-container-the-screen), it sees Zygone's Wayland socket at
`/run/zygone/wayland-0`, with the pipes `speaker` for
[sound](SOUND.md) and `control` for [settings](USAGE.md#from-inside-the-guest). A desktop that connects to the
socket sees this:

- **One screen,** with the phone's own size, its refresh rate, and its real size in millimetres. Desktops
  pick their scale from that. On a phone with a camera notch, the screen begins below the notch, unless
  "Use the camera area" is on in [Zygone's menu](INPUT.md#zygones-menu).
- **One window fills it.** Every window gets the whole screen, so a desktop is one window.
- **Whole scales,** from 1 to 8. There are no scales in between.
- **Touch,** from the start. A mouse and a keyboard appear when one is plugged in, and the touchscreen can be
  a touchpad. See [Touch, mouse and keyboard](INPUT.md).
- **Pictures drawn by the CPU or by the GPU.** A GPU's own pictures (`linux-dmabuf`) are shown without a copy
  where the phone takes them. See [Drawing with the phone's GPU](#drawing-with-the-phones-gpu).

## The container

A [Droidspaces](https://github.com/ravindu644/Droidspaces-OSS) container that boots systemd. Debian 13 was
tested, with the versions under [Tested with](#tested-with).

Install one desktop, with PulseAudio for sound and `mesa-utils` for the GPU check further down:

```
apt install plasma-desktop kwin-wayland pulseaudio mesa-utils       # Plasma
apt install plasma-mobile maliit-keyboard pulseaudio mesa-utils     # Plasma Mobile
apt install xfce4 xwayland pulseaudio mesa-utils                    # XFCE
```

PulseAudio plays into Zygone's pipe with one more file, on [Sound](SOUND.md#pulseaudio).

> [!WARNING]
> Leave **Configure Termux:X11** off in the container's settings. Zygone is the screen. With that toggle on,
> Droidspaces sets `DISPLAY=:5`, Termux:X11's display, in every login shell (`src/boot/env.c` and
> `TX11_DISPLAY_NUM` in `src/include/android/android.h` there), and the XFCE images' `xfce-autostart.service`
> starts a second XFCE there at boot
> ([Droidspaces' guide](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#a-desktop-that-starts-at-boot)).

## Give the container the screen

Zygone keeps its socket and pipes in a folder on the phone, `/data/local/zygone/guest`. A container sees them
when that folder is bound to `/run/zygone` in it. Add the bind mount once, in Droidspaces:

1. **Open the container's menu:** tap its card while it is stopped, or press and hold it.
2. **Edit Container Configuration,** then **Bind Mounts**, under Advanced Options.
3. **Add Bind Mount.** Set **Folder on the phone** to `/data/local/zygone/guest`, which you can type in the
   folder picker, and **Path in the container** to `/run/zygone`. Leave the switches below off, and tap
   **Add**.
4. **Save Changes.** The bind comes with the container's next start.

On Droidspaces' command line it is `-B /data/local/zygone/guest:/run/zygone` on `start`, which Droidspaces
keeps in the container's settings, or the line `bind_mounts=/data/local/zygone/guest:/run/zygone` in its
`container.config`. [`zygone takeover -n`](USAGE.md#takeover) adds it the same way. Droidspaces' own page on
bind mounts is
[Container settings](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Features.md#bind-mounts),
and its app is on
[Android app guide](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Usage-Android-App.md#containers).

The folder is always there, so a container that restarts gets it again, with the socket in it. One
container's desktop is shown at a time: give the bind to several containers, and the first desktop to connect
has the screen until it is gone.

## The units

Each desktop gets a service, which runs it, and a path unit, which starts the service when Zygone's screen
comes.

- **It starts when the container starts.** Zygone's daemon runs from the phone's boot, so the socket is there
  when the container boots, and the service's own start at boot brings the desktop up.
- **It starts when Zygone starts.** Zygone makes the socket under another name and gives it its name last
  (`make_files()` in `src/session/session.c`). The path unit sees it come and starts the desktop.
- **Logging out gives the phone back to Android.** The socket does not change then, so the desktop stays down
  and does not start again. It comes back when the container restarts, or when the daemon starts again.
- **In a [takeover](TAKEOVER.md),** Zygone starts the container, and the desktop comes up during its boot, the
  same way.

### The wait script

The service's start at boot waits for the socket with this script. In a container that boots without Zygone,
it gives up after 20 seconds and the desktop is skipped, without an error.

`/usr/local/sbin/zygone-wait`, made executable with `chmod 755 /usr/local/sbin/zygone-wait`:

```sh
#!/bin/sh
# Succeeds once Zygone's screen is here. Fails after 20 seconds without it.
for i in $(seq 100); do [ -S /run/zygone/wayland-0 ] && exit 0; sleep 0.2; done
exit 1
```

### Plasma

`/etc/systemd/system/zygone-plasma.service`:

```ini
[Unit]
Description=Plasma on Zygone's screen
Conflicts=zygone-plasma-mobile.service zygone-xfce.service zygone-x.service
After=dbus.service

[Service]
# At the container's boot Zygone may come first, before the path unit runs.
ExecCondition=/usr/local/sbin/zygone-wait
Environment=HOME=/root XDG_RUNTIME_DIR=/run/user/0 WAYLAND_DISPLAY=/run/zygone/wayland-0
ExecStartPre=/bin/mkdir -p -m 700 /run/user/0
ExecStartPre=-/usr/bin/pulseaudio --daemonize=yes --exit-idle-time=-1
ExecStart=/usr/bin/dbus-run-session /usr/bin/startplasma-wayland
TimeoutStopSec=5

[Install]
WantedBy=multi-user.target
```

`/etc/systemd/system/zygone-plasma.path`:

```ini
[Unit]
Description=Start zygone-plasma.service when Zygone's screen comes

[Path]
# Fires when Zygone's socket comes, and when it goes at zygone stop: zygone-wait then skips that start. A log
# out does not fire it, so the phone goes back to Android.
PathChanged=/run/zygone/wayland-0
Unit=zygone-plasma.service

[Install]
WantedBy=multi-user.target
Also=zygone-plasma.service
```

### Plasma Mobile

`/etc/systemd/system/zygone-plasma-mobile.service`:

```ini
[Unit]
Description=Plasma Mobile on Zygone's screen
Conflicts=zygone-plasma.service zygone-xfce.service zygone-x.service
After=dbus.service

[Service]
# At the container's boot Zygone may come first, before the path unit runs.
ExecCondition=/usr/local/sbin/zygone-wait
Environment=HOME=/root XDG_RUNTIME_DIR=/run/user/0 WAYLAND_DISPLAY=/run/zygone/wayland-0
ExecStartPre=/bin/mkdir -p -m 700 /run/user/0
ExecStartPre=-/usr/bin/pulseaudio --daemonize=yes --exit-idle-time=-1
ExecStart=/usr/bin/dbus-run-session /usr/bin/startplasmamobile
TimeoutStopSec=5

[Install]
WantedBy=multi-user.target
```

`/etc/systemd/system/zygone-plasma-mobile.path`:

```ini
[Unit]
Description=Start zygone-plasma-mobile.service when Zygone's screen comes

[Path]
# Fires when Zygone's socket comes, and when it goes at zygone stop: zygone-wait then skips that start. A log
# out does not fire it, so the phone goes back to Android.
PathChanged=/run/zygone/wayland-0
Unit=zygone-plasma-mobile.service

[Install]
WantedBy=multi-user.target
Also=zygone-plasma-mobile.service
```

### XFCE, through Xwayland

XFCE draws with X11, so it needs Xwayland, the X server that draws into a Wayland window. `zygone-x.service`
runs it as display `:1`, at the panel's own size. `zygone-xfce.service` is bound to it: the two start and stop
together, and `zygone-x.service` needs no path unit of its own.

`/etc/systemd/system/zygone-x.service`:

```ini
[Unit]
Description=X11 on Zygone's screen, through Xwayland
Conflicts=zygone-plasma.service zygone-plasma-mobile.service
# Xwayland ends with XFCE's session, so that a log out gives the phone back.
BindsTo=zygone-xfce.service

[Service]
# Zygone deletes its socket when it stops, which starts this unit too: wait for Zygone, or skip.
ExecCondition=/usr/local/sbin/zygone-wait
Environment=XDG_RUNTIME_DIR=/run/user/0 WAYLAND_DISPLAY=/run/zygone/wayland-0
ExecStartPre=/bin/mkdir -p -m 700 /run/user/0
ExecStart=/usr/bin/Xwayland :1 -noreset
ExecStartPost=/bin/sh -c 'for i in $(seq 100); do [ -S /tmp/.X11-unix/X1 ] && exit 0; sleep 0.1; done; exit 1'
TimeoutStopSec=3
```

`/etc/systemd/system/zygone-xfce.service`:

```ini
[Unit]
Description=XFCE on Zygone's screen
Conflicts=zygone-plasma.service zygone-plasma-mobile.service
BindsTo=zygone-x.service
After=zygone-x.service dbus.service

[Service]
# At the container's boot Zygone may come first, before the path unit runs.
ExecCondition=/usr/local/sbin/zygone-wait
Environment=HOME=/root XDG_RUNTIME_DIR=/run/user/0 DISPLAY=:1
ExecStartPre=-/usr/bin/pulseaudio --daemonize=yes --exit-idle-time=-1
ExecStart=/usr/bin/startxfce4
TimeoutStopSec=3

[Install]
WantedBy=multi-user.target
```

`/etc/systemd/system/zygone-xfce.path`:

```ini
[Unit]
Description=Start zygone-xfce.service when Zygone's screen comes

[Path]
# Fires when Zygone's socket comes, and when it goes at zygone stop: zygone-wait then skips that start. A log
# out does not fire it, so the phone goes back to Android.
PathChanged=/run/zygone/wayland-0
Unit=zygone-xfce.service

[Install]
WantedBy=multi-user.target
Also=zygone-xfce.service
```

### Turn one on

Enable the path unit of one desktop, here Plasma's:

```
systemctl daemon-reload && systemctl enable --now zygone-plasma.path
```

The others are `zygone-plasma-mobile.path` and `zygone-xfce.path`. Enable one only: two enabled desktops start
together. The path's `Also=` line enables its service too, which gives the start at boot. Run the line again
after you add or change any of these files, the GPU's drop-ins below included. From the container's next start
on, the desktop comes by itself.

### Switch desktops

Turn the old one off, and the new one on:

```
systemctl disable --now zygone-plasma.path
systemctl daemon-reload && systemctl enable --now zygone-xfce.path
```

## Inside the desktop

### Plasma and Plasma Mobile

- **Use a whole scale.** With a scale like 1.5 a nested KWin 6.3.6 reads touches in other units than it
  draws. For any other size use [`zygone scale`](USAGE.md#scale): Plasma at 200 % with `zygone scale 75`
  looks like 150 %.
- **Do not rotate the screen in the desktop.** A nested KWin 6.3.6 draws its own rotation squeezed and does
  not turn touches. Turn it with [Zygone's menu](INPUT.md#zygones-menu) or [`zygone rotate`](USAGE.md#rotate):
  the desktop then sees a panel of the turned shape and needs no rotation of its own.
- **The mouse's speed** is set with `zygone mouse`, not in Plasma's settings. See
  [Touch, mouse and keyboard](INPUT.md#the-mouses-speed).
- **The volume applet** may say that it found no devices while sound plays. See
  [Sound](SOUND.md#plasmas-volume-applet-finds-no-device).
- **The on-screen keyboard comes up for a finger, not for the pointer.** With `maliit-keyboard` set as KWin's
  keyboard (`InputMethod=/usr/share/applications/com.github.maliit.keyboard.desktop` and
  `VirtualKeyboardEnabled=true` under `[Wayland]` in `kwinrc`), it opens when a text field is tapped by plain
  touch, and not when the same field is clicked in touchpad mode. Tap with three fingers first.

### XFCE

- **XFCE can keep a wrong size.** It may save 1280x960, the size Xwayland has for a moment at its start, as
  its display setting, and use it from then on. Delete
  `~/.config/xfce4/xfconf/xfce-perchannel-xml/displays.xml`.
- **A finger held on the desktop opens no menu.** Plain touch has no mouse buttons. In touchpad mode a tap
  with two fingers is the right button. See [Touch, mouse and keyboard](INPUT.md#the-touchscreen-as-a-touchpad).

## Drawing with the phone's GPU

Zygone shows whatever pictures it is given, and the guest decides who draws them: the phone's CPU, or its
GPU. Zygone does the same either way. A desktop that runs but feels slow is often drawn by the CPU.

### Who draws now

In a terminal in the desktop:

```
eglinfo -B -p wayland | grep renderer     # Wayland programs
glxinfo -B | grep renderer                # X11 programs
```

| The renderer reads | Who draws |
|---|---|
| `llvmpipe (LLVM ...)` | The CPU. Fine for a desktop and 2D programs, slow for 3D (Mesa's `lp_screen.c`) |
| `virgl (Mali-G57 MC2)` | The phone's GPU through VirGL, named in the brackets. Seen on the Galaxy A16 |
| `FD610` | The Adreno 610 itself, through lfdevs' Mesa below. Seen on the Galaxy M14 |
| `zink Vulkan ...(...)` | OpenGL on top of the Vulkan driver in the brackets, such as PanVK on a Mali (Mesa's `zink_screen.c`) |

A program that prints `libEGL warning: egl: failed to create dri2 screen` and then runs on `llvmpipe` found no
GPU driver it could start. Nothing is broken: the guest has no way to the GPU yet.

To find your GPU, in a root shell on the phone:

```
ls /dev | grep -E 'kgsl|mali|pvr'
```

`kgsl-3d0` is an Adreno, the GPU of a Snapdragon. `mali0` is a Mali, `pvrsrvkm` a PowerVR. These are the names
Droidspaces looks for when it passes a GPU into a container (`src/hw/gpu.c` there).

### Adreno: Turnip

1. **Install lfdevs' Mesa,** following
   [Droidspaces' Turnip steps](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#turnip),
   with [GPU Access](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Features.md#gpu-access)
   on, Configure VirGL 3D Acceleration off, and Configure Termux:X11 off. The tested build is
   [mesa-for-android-container](https://github.com/lfdevs/mesa-for-android-container) release
   `mesa-27.0.0-devel-20261129-r1`, its `debian_trixie_arm64` tarball. A user other than root needs the
   `droidspaces-gpu` group.
2. **Give the desktop its variables in a drop-in.** The Environment Variables of those steps reach login
   shells only. systemd starts its services with a clean environment: on the M14, `systemctl
   show-environment` lists `LANG` and `PATH` and nothing else. Put this file at both
   `/etc/systemd/system/zygone-plasma.service.d/turnip.conf` and
   `/etc/systemd/system/zygone-plasma-mobile.service.d/turnip.conf`, since a drop-in reaches its own unit only:

   ```ini
   # Adreno: lfdevs' mesa-for-android-container 27.0.0-devel-20261129-r1 (Turnip and the kgsl GL driver).
   [Service]
   Environment=MESA_LOADER_DRIVER_OVERRIDE=kgsl MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0 DMD_VA_BO_SYNC=0
   ```

3. **Run the enable line again,** and check the renderer line: it reads `FD610` on the M14.

What each variable does:

- **`MESA_LOADER_DRIVER_OVERRIDE=kgsl`** picks that Mesa's kgsl OpenGL driver, which KWin draws with.
- **`MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0`** makes programs wait for their own GPU work before they hand a
  picture to the desktop. Without it KWin showed Firefox's old frames now and then.
- **`DMD_VA_BO_SYNC=0`** switches off a cache flush in that Mesa. With the flush on, every program under KWin
  got every second refresh. The flush is there for that Mesa's video bridge, and video through the bridge was
  not tried with it off.

What each one changed, in numbers, is in [Devices](DEVICES.md#the-guests-mesa-settings-measured).

**The whole desktop on Zink instead,** with `MESA_LOADER_DRIVER_OVERRIDE=zink`, also needs
`MESA_VK_DEVICE_SELECT_FORCE_DEFAULT_DEVICE_DRI3=1` in the same line. Without it Zink looks for the Vulkan device
of the display node that Zygone names, Turnip on kgsl has no such node, and KWin composites on the CPU
(llvmpipe) and turns its animations off. That Mesa's own comment says so (`zink_screen.c`,
`zink_force_default_device_dri3()`). With it, KWin on the M14 drew with "zink Vulkan 1.3 (Turnip Adreno 610)".
Which of the two is faster was not measured. On Arch, lfdevs' Turnip `1:27.0.0-94` does not load at all:
it needs `libdisplay-info.so.3`, and Arch now has only `.so.4`
([#143](https://github.com/lfdevs/mesa-for-android-container/issues/143)). Zink then falls back to llvmpipe. The
kgsl driver does not need that library, and Plasma on kgsl keeps its animations.

**X11 programs on an Adreno.** That Mesa sends a plain picture to an X server marked with a number only
Termux:X11 knows. Xwayland refuses it, and an X11 OpenGL program that uses the kgsl driver gets `X error: 11`,
then crashes. `glxinfo` still names the GPU. Reported as
[lfdevs/mesa-for-android-container#142](https://github.com/lfdevs/mesa-for-android-container/issues/142).
Until a build with the fix is out:

- **XFCE:** give the Xwayland unit the kgsl driver, and not XFCE's own unit. Put this at
  `/etc/systemd/system/zygone-x.service.d/turnip.conf`:

  ```ini
  # Adreno: Xwayland draws with the kgsl driver. XFCE's programs then get Zink on Turnip.
  [Service]
  Environment=MESA_LOADER_DRIVER_OVERRIDE=kgsl DMD_VA_BO_SYNC=0
  ```

  XFCE's OpenGL programs then run on Zink over Turnip. On the M14, full-screen glxgears ran at 84 FPS, against
  50 on the CPU (llvmpipe). Programs that draw with EGL on X11, such as `es2gears_x11`, stay on llvmpipe.
- **Plasma and Plasma Mobile:** KWin's own Xwayland has the kgsl driver from the unit's drop-in, and so does
  every program started from the desktop. Start an X11 OpenGL program without it, and it runs on Zink over
  Turnip, at 86 FPS in glxgears on the M14:

  ```
  env -u MESA_LOADER_DRIVER_OVERRIDE glxgears
  ```

### Mali, natively (advanced)

The Galaxy S10 and the Galaxy A16 run Plasma, Plasma Mobile and XFCE on their Mali. These are not steps for a
stock phone:

- **Mesa** from [ravindu644/mesa-for-android-container, branch `zygone/wayland-dmabuf`](https://github.com/ravindu644/mesa-for-android-container/tree/zygone/wayland-dmabuf),
  built into `/opt/mali-mesa`. Its PanVK, Mesa's Vulkan driver for Mali, talks to the phone's own kernel
  driver, kbase, and Zink runs OpenGL on top of it. The CI's Debian tarball unpacks into a folder, and its
  `usr/share/vulkan/icd.d/panfrost_icd.aarch64.json` names `/usr/lib/aarch64-linux-gnu/libvulkan_panfrost.so`.
  Change that `library_path` to `/opt/mali-mesa/usr/lib/aarch64-linux-gnu/libvulkan_panfrost.so`, or Vulkan
  finds no GPU and KWin falls back to QPainter, with no OpenGL.
- **With KWin 6.8 or newer, use `7dda980` or a later build.** Older builds put Zink on Mesa's software EGL
  device, and KWin 6.8 then turns its animations off: Arch's KWin 6.8.4 on the S10 loaded 11 effects with
  `fdde9c0` and 29 with `7dda980`, and 29 on the A16
  ([lfdevs/mesa-for-android-container#144](https://github.com/lfdevs/mesa-for-android-container/issues/144)).
- **A build links the libraries of the day it was built.** On Arch, which updates them all the time, install
  the newest build after a system upgrade. `fdde9c0` needs `libdisplay-info.so.3`, and Arch now has only
  `.so.4`, which `7dda980` links.
- **A kernel with kbase's dma-fence support,** and `vgem` for a render node. On the A16 the patched kbase and
  `vgem.ko` are swapped into the running kernel, and Android's UI restarts once. The kernel changes and the swap
  script are in [mali-container-gpu](https://github.com/ravindu644/mali-container-gpu) (`raw/kernel/` and
  `raw/device/kbase-swap/`).
- **XFCE's OpenGL** on the S10 runs on Panfrost, Mesa's OpenGL driver for Mali, straight on kbase, from
  [ravindu644/tensor-g1-proot-gpu](https://github.com/ravindu644/tensor-g1-proot-gpu/tree/zygone/mediatek-atoms),
  built into `/opt/panfrost-kbase`.
- **Each desktop's unit needs its own drop-in.** A unit without one draws with Debian's Mesa. On the S10,
  Plasma Mobile glitched until its unit got a copy of Plasma's.

The S10's drop-ins, as the worked example.

`/etc/systemd/system/zygone-plasma.service.d/mali.conf`:

```ini
# KWin and Plasma on the S10's Mali-G76 (Bifrost v7): Zink on PanVK, EGL and GBM from the Mesa fork in
# /opt/mali-mesa, GBM on the kernel's vgem render node. PanVK names that node as its device. Delete this
# file to go back to Debian's Mesa.
[Service]
Environment=GALLIUM_DRIVER=zink MESA_LOADER_DRIVER_OVERRIDE=zink
Environment=LD_LIBRARY_PATH=/opt/mali-mesa/usr/lib/aarch64-linux-gnu
Environment=LIBGL_DRIVERS_PATH=/opt/mali-mesa/usr/lib/aarch64-linux-gnu/dri
Environment=GBM_BACKENDS_PATH=/opt/mali-mesa/usr/lib/aarch64-linux-gnu/gbm
Environment=__EGL_VENDOR_LIBRARY_FILENAMES=/opt/mali-mesa/usr/share/glvnd/egl_vendor.d/50_mesa.json
Environment=VK_DRIVER_FILES=/opt/mali-mesa/usr/share/vulkan/icd.d/panfrost_icd.aarch64.json
Environment=PANVK_KBASE_DRM_NODE=/dev/dri/renderD128
# kbase fences the exported dma-bufs (CONFIG_MALI_DMA_FENCE in the kernel).
Environment=PANVK_KBASE_EXTRES=1
# PanVK runs Bifrost only when asked.
Environment=PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1
```

`/etc/systemd/system/zygone-plasma-mobile.service.d/mali.conf`:

```ini
# Plasma Mobile on the S10's Mali-G76 (Bifrost v7): Zink on PanVK, EGL and GBM from the Mesa fork in
# /opt/mali-mesa, GBM on the kernel's vgem render node. PanVK names that node as its device. Delete this
# file to go back to Debian's Mesa.
[Service]
Environment=GALLIUM_DRIVER=zink MESA_LOADER_DRIVER_OVERRIDE=zink
Environment=LD_LIBRARY_PATH=/opt/mali-mesa/usr/lib/aarch64-linux-gnu
Environment=LIBGL_DRIVERS_PATH=/opt/mali-mesa/usr/lib/aarch64-linux-gnu/dri
Environment=GBM_BACKENDS_PATH=/opt/mali-mesa/usr/lib/aarch64-linux-gnu/gbm
Environment=__EGL_VENDOR_LIBRARY_FILENAMES=/opt/mali-mesa/usr/share/glvnd/egl_vendor.d/50_mesa.json
Environment=VK_DRIVER_FILES=/opt/mali-mesa/usr/share/vulkan/icd.d/panfrost_icd.aarch64.json
Environment=PANVK_KBASE_DRM_NODE=/dev/dri/renderD128
# kbase fences the exported dma-bufs (CONFIG_MALI_DMA_FENCE in the kernel).
Environment=PANVK_KBASE_EXTRES=1
# PanVK runs Bifrost only when asked.
Environment=PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1
```

`/etc/systemd/system/zygone-xfce.service.d/mali.conf`:

```ini
# XFCE's GL apps on the S10's Mali-G76 (Bifrost): Panfrost GL straight on kbase, from
# ravindu644/tensor-g1-proot-gpu (zygone/mediatek-atoms, f3ef883) in /opt/panfrost-kbase. Zink on PanVK
# drew black or broken frames on Bifrost (19 December 2026); Panfrost drew glxgears right at 200 fps.
# Delete this file to go back to software GL.
[Service]
Environment=LD_LIBRARY_PATH=/opt/panfrost-kbase/lib
Environment=LIBGL_DRIVERS_PATH=/opt/panfrost-kbase/lib/dri
```

`/etc/systemd/system/zygone-x.service.d/mali-x.conf`:

```ini
# Xwayland without glamor, and without -fullscreen: with wp_viewporter that keeps a 640x480 X screen and
# stretches it. Xwayland without: glamor on Zink over PanVK on kbase crashed in Zink's submit thread on the A16
# (18 December 2026). X's 2D drawing stays on the CPU; GL clients run on the Mali through Zink, set in
# zygone-xfce's mali.conf. Delete this file to go back.
[Service]
ExecStart=
ExecStart=/usr/bin/Xwayland :1 -noreset -shm
```

The A16, a Mali-G57 (Valhall), runs the same `mali.conf` without the `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` line,
which only Bifrost needs. Its units start PipeWire instead of PulseAudio: see [Sound](SOUND.md#pipewire).

### No custom Mesa: XFCE on VirGL or llvmpipe

XFCE needs no Mesa of your own, on any GPU.

- **llvmpipe,** the CPU: nothing to do. It is what Mesa uses when it has no GPU driver.
- **VirGL:** a server on the Android side draws for the guest, on the phone's GPU.
  1. Install the Termux app and run Droidspaces' setup script in it, as in
     [its one-time setup](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#one-time-setup-on-android).
     The Termux:X11 app is not needed: Droidspaces starts the VirGL server on its own toggle.
  2. Turn on
     [Configure VirGL 3D Acceleration](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Features.md#configure-virgl-3d-acceleration),
     leave Configure Termux:X11 off, and start the container.
  3. Give XFCE Droidspaces' variable in a drop-in, `/etc/systemd/system/zygone-xfce.service.d/virgl.conf`,
     then run the enable line again. This drop-in was not run as written:

     ```ini
     [Service]
     Environment=GALLIUM_DRIVER=virpipe
     ```

  4. Check the renderer line: it reads `virgl (` and your GPU's name. If it stays `llvmpipe`, see
     [Droidspaces' VirGL notes](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#virgl).

On the Galaxy A16 under XFCE, `glmark2` on VirGL against llvmpipe: 44 against 8 fps in `refract`, 21 against 3
in `terrain`. See [Devices](DEVICES.md#the-guests-gpu-is-the-guests-business).

## Tested with

21 December 2026, Zygone at commit `c59a7bf`, with the units on this page:

| | Galaxy M14 | Galaxy S10 |
|---|---|---|
| Phone | SM-M145F, Snapdragon 680, Adreno 610, Android 15 | Exynos 9820, Mali-G76 MC12, Android 15 custom ROM |
| Kernel | `5.15.167-android13-8-ravindu644-dev-ab` | `4.14.356-openela-rc1-ExtremeKernel-ravindu644` |
| Guest | Debian GNU/Linux 13 (trixie), a Droidspaces container with systemd | the same |
| KWin, Plasma | `kwin-wayland` 4:6.3.6-1+deb13u1, `plasma-workspace` 4:6.3.6-2 | the same |
| Plasma Mobile | `plasma-mobile` 6.3.6-3 | the same |
| XFCE | `xfce4` 4.20.1, `xfce4-session` 4.20.2-2 | `xfce4` 4.20.1 |
| Xwayland | `xwayland` 2:24.1.6-1 | the same |
| Debian's Mesa | 25.0.7-2+deb13u1, installed, not used for the desktop | the same |
| The desktop's Mesa | lfdevs' mesa-for-android-container 27.0.0-devel-20261129-r1, `debian_trixie_arm64`, git `406c855703`: Turnip and the kgsl OpenGL driver | ravindu644/mesa-for-android-container `zygone/wayland-dmabuf` at `fdde9c0`, in `/opt/mali-mesa`: PanVK on kbase and Zink |
| XFCE's OpenGL | Zink on Turnip, with the `zygone-x` drop-in under [X11 programs on an Adreno](#adreno-turnip) | Panfrost on kbase, ravindu644/tensor-g1-proot-gpu `zygone/mediatek-atoms` at `f3ef883`, in `/opt/panfrost-kbase` |
| Drop-ins | `turnip.conf` for Plasma, Plasma Mobile and Xwayland | the four `mali.conf` and `mali-x.conf` files |
| Sound | PulseAudio 17.0, started by the unit | PulseAudio, started by the unit |

What was run that day:

- **Plasma, Android's UI on, on both phones:** it started by itself with Zygone. Stopped, as by a logout, it
  stayed down, and Android was back. After `zygone stop` and a new start of Zygone (then `zygone start`, now
  `zygone daemon`) it was back.
- **Plasma in a takeover, on the M14,** with the container stopped first, so that Zygone booted it: Plasma came
  up during the container's boot. `zygone stop` gave Android back and stopped the container.
- **XFCE, on the M14,** with an earlier path unit (`PathExists=`): it started with Zygone, both units ended when
  it stopped, and it came back with the next start. The `PathChanged=` unit above was not run with XFCE.
  `PathExists=` started the desktop again after every logout, which is why it was replaced.
- **Plasma Mobile's** units were installed on both phones. Its path unit was not run.

## Did it work

- **The desktop came up by itself** when the container started.
- **The renderer line names the GPU,** not `llvmpipe`, when you set up a GPU above.
- **Zygone's log says how the picture goes.** In a root shell on the phone, `logcat -s zygone`.
  "the desktop is shown as it is", or "shown as 2 layers", means without a copy. "the desktop is copied:"
  and a reason means Zygone copies each picture, as the S10 does with a single one. Either way it is on the
  screen.
- **A score inside a desktop is not the check.** vkmark or glmark2 inside Plasma measures the desktop's
  compositor more than the GPU. See [Benchmarks](BENCHMARKS.md), and what to measure instead.

---

Previous: [Getting started](INSTALL.md) | Next: [Touch, mouse and keyboard](INPUT.md)
