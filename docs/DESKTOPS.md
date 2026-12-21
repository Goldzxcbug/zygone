# Desktops

What a desktop in the guest gets from Zygone, and the settings that the desktops tried so far needed in the
guest. Zygone never starts a desktop and carries no patch for one: you install and start it yourself.
[Getting started](INSTALL.md) comes before this page. Which desktop ran on which phone is in
[Devices](DEVICES.md).

## What the guest gets

Zygone makes four files in the guest's `/run/zygone`: the Wayland socket `wayland-0`, the file `env`, the
pipe `speaker` for [sound](SOUND.md), and the pipe `control` for
[settings](USAGE.md#from-inside-the-guest). A desktop then sees this:

- **One screen,** with the phone's own size, its refresh rate, and its real size in millimetres. Desktops
  pick their scale from that. On a phone with a camera notch, the screen begins below the notch, unless
  "Use the camera area" is on in [Zygone's menu](INPUT.md#zygones-menu).
- **One window fills it.** Every window gets the whole screen, so a desktop is one window.
- **Whole scales.** A desktop may draw at a scale of 1 to 8, in whole numbers. Scales in between are not
  there yet.
- **Touch,** from the start. A mouse and a keyboard appear when one is plugged in, and the touchscreen can be
  a touchpad. See [Touch, mouse and keyboard](INPUT.md).
- **Pictures drawn by the CPU or by the GPU.** See [Drawing with the phone's GPU](#drawing-with-the-phones-gpu).

## Starting a desktop

In a shell inside the guest, with `zygone start` already waiting:

```
. /run/zygone/env
```

That sets `WAYLAND_DISPLAY` to the socket. Then start your desktop with its own command. A Wayland desktop
connects by itself and runs as a window of Zygone, which desktops call nested.

An X11 desktop needs Xwayland in between. Xwayland is the X server that draws into a Wayland window.
Zygone's own tests start a stock one like this, and X11 programs then use display `:1`:

```
Xwayland :1 -shm
```

It is told the panel's size and takes it. With `-fullscreen` Xwayland keeps a screen of 640x480 instead, or
the size given with `-geometry`, and the panel shows it stretched.

These are the commands that started each desktop in the Debian 13 container on the Galaxy M14, as root, each
from a systemd unit with `WAYLAND_DISPLAY=/run/zygone/wayland-0` and `XDG_RUNTIME_DIR=/run/user/0` (a folder
that the unit makes first, with `mkdir -p -m 700`):

```
dbus-run-session startplasma-wayland                   # Plasma
dbus-run-session startplasmamobile                     # Plasma Mobile
Xwayland :1 -fullscreen -noreset                       # XFCE: first this,
DISPLAY=:1 startxfce4                                  # then this
WLR_BACKENDS=wayland dbus-run-session phoc -S -C phoc.ini -E start-phosh    # Phosh
```

`start-phosh` is a script of two lines there: `squeekboard &` and `exec /usr/libexec/phosh --unlocked`.

## XFCE, through Xwayland

Ran on the Galaxy A16, S10 and M14, with a stock Xwayland.

- **The `-fullscreen` above was ignored then.** Xwayland 24.1.6 printed
  `missing viewport support in the compositor, ignoring fullscreen`, because Zygone had no `wp_viewporter`.
  Now that it has, leave `-fullscreen` out, or the screen is 640x480.
- **XFCE can keep a wrong size.** It saved 1280x960, the size Xwayland has for a moment at its start, as
  its display setting, and used it from then on. Delete
  `~/.config/xfce4/xfconf/xfce-perchannel-xml/displays.xml`.
- **A finger held on the desktop opens no menu.** Plain touch has no mouse buttons. In touchpad mode a tap
  with two fingers is the right button.
- **OpenGL without a GPU in the guest** went through VirGL on the Galaxy A16. VirGL's server ran on the
  Android side, and Droidspaces put its socket into the container. The numbers are in
  [Devices](DEVICES.md#the-guests-gpu-is-the-guests-business).

## Plasma and Plasma Mobile

Plasma 6.3.6 with stock KWin, drawn by the GPU, and Plasma Mobile 6.3.6 ran on the Galaxy M14.

- **Use a whole scale.** With a scale like 1.5 a nested KWin 6.3.6 reads touches in other units than it
  draws. For any other size use [`zygone scale`](USAGE.md#scale): Plasma at 200 % with `zygone scale 75`
  looks like 150 %.
- **Do not rotate the screen in the desktop.** A nested KWin 6.3.6 draws its own rotation squeezed and
  does not turn touches. Turn it with [Zygone's menu](INPUT.md#zygones-menu) or
  [`zygone rotate`](USAGE.md#rotate): the desktop then sees a panel of the turned shape and needs no rotation
  of its own.
- **The mouse's speed** is set with `zygone mouse`, not in Plasma's settings. See
  [Touch, mouse and keyboard](INPUT.md#the-mouses-speed).
- **The volume applet** may say that it found no devices while sound plays. See [Sound](SOUND.md).
- **The on-screen keyboard comes up for a finger, not for the pointer.** With `maliit-keyboard` installed and
  set as KWin's keyboard (`InputMethod=/usr/share/applications/com.github.maliit.keyboard.desktop` and
  `VirtualKeyboardEnabled=true` under `[Wayland]` in `kwinrc`), it opened when a text field was tapped by
  plain touch, and not when the same field was clicked in touchpad mode. Tap with three fingers first.

## Phosh

Phosh 0.46, with phoc on wlroots 0.18.2, ran on the Galaxy M14 on 18 December 2026, drawn by its GPU. It
needed one thing in the guest:

- **UPower without its own users.** Phosh waited 52 seconds for UPower, which the M14's kernel cannot start
  with `PrivateUsers=yes`, because it has no user namespaces. With this drop-in Phosh was ready in 1.4
  seconds:

  ```
  # /etc/systemd/system/upower.service.d/zygone.conf
  [Service]
  PrivateUsers=no
  ```

## Drawing with the phone's GPU

Zygone shows whatever pictures it is given, and the guest decides who draws them: the phone's CPU, or its
GPU. Zygone does the same either way. A desktop that runs but feels slow is often drawn by the CPU.

A guest that has the phone's GPU may hand over the GPU's own pictures (`linux-dmabuf`). Where one fills the
screen and the phone takes it, it is shown without a copy.

### What draws now

Install `mesa-utils` in the guest. In Debian 13 it has `eglinfo`, `glxinfo` and `es2gears_wayland`. Then ask
Mesa, in a shell where your desktop's programs run:

```
eglinfo -B -p wayland | grep renderer     # Wayland programs, after . /run/zygone/env
glxinfo -B | grep renderer                # X11 programs, with DISPLAY set to your Xwayland, :1 above
```

The renderer line names who draws:

| The renderer reads | Who draws | Source |
|---|---|---|
| `llvmpipe (LLVM ...)` | The CPU. Fine for a desktop and 2D programs, slow for 3D | Mesa's `lp_screen.c` |
| `virgl (Mali-G57 MC2)` | The phone's GPU through VirGL. The GPU's own name is in the brackets | The Galaxy A16, [Devices](DEVICES.md) |
| `FD610` | The Adreno 610 itself, through lfdevs' Mesa below | The Galaxy M14, [Devices](DEVICES.md) |
| `zink Vulkan ...(...)` | OpenGL on top of the Vulkan driver named in the brackets, such as Turnip on an Adreno | Mesa's `zink_screen.c` |

**`failed to create dri2 screen` means the CPU.** A program that prints
`libEGL warning: egl: failed to create dri2 screen` and then runs with `llvmpipe` found no GPU driver it
could start. Mesa's `eglInitialize()` then tries Zink, and then software only (`src/egl/main/eglapi.c` in
Mesa 25.0, Debian 13's). A tester saw exactly this with `es2gears_wayland` on a Galaxy M55, a Snapdragon,
before giving the guest its Adreno: it ran, on the CPU. Nothing is broken. The guest has no way to the GPU yet, and the next part gives it one.

### Which way to pick

Find your GPU first. In a root shell on the phone:

```
ls /dev | grep -E 'kgsl|mali|pvr'
```

`kgsl-3d0` is an Adreno, the GPU of a Snapdragon. `mali0` is a Mali, `pvrsrvkm` a PowerVR. These are the
names Droidspaces looks for when it passes a GPU into a container (`src/hw/gpu.c` there).

| GPU | Way | Source |
|---|---|---|
| Adreno | Turnip: lfdevs' Mesa for containers in the guest, and the container's **GPU Access** | [Droidspaces' table](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#three-ways-to-render-on-android). Ran on the Galaxy M14 |
| Mali, PowerVR | VirGL: a server on the Android side draws for the guest | [Droidspaces' table](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#three-ways-to-render-on-android). Ran on the Galaxy A16's Mali |
| Any | llvmpipe, the CPU. Nothing to do: it is what Mesa uses when there is nothing else | [Droidspaces' table](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#three-ways-to-render-on-android), and `eglapi.c` above |

Droidspaces' guide is written for Termux:X11, its own way to show a desktop. Under Zygone one thing changes
in both ways below: **leave Configure Termux:X11 off.** Zygone is the screen. With that toggle on,
Droidspaces sets `DISPLAY=:5`, Termux:X11's display, in every login shell (`src/boot/env.c` and
`TX11_DISPLAY_NUM` in `src/include/android/android.h` there), and X11 programs go there instead of to your
Xwayland.

### Adreno: Turnip

1. Follow [Droidspaces' Turnip steps](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#turnip),
   with Configure Termux:X11 off. They install
   [mesa-for-android-container](https://github.com/lfdevs/mesa-for-android-container) in the guest, turn on
   [GPU Access](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Features.md#gpu-access)
   with VirGL off, and set the variables. A user other than root needs the group that page names.
2. Check the renderer line, as above.

Under KWin, on the Galaxy M14, the desktop needed three variables in its environment:

```
MESA_LOADER_DRIVER_OVERRIDE=kgsl
MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0
DMD_VA_BO_SYNC=0
```

1. `MESA_LOADER_DRIVER_OVERRIDE=kgsl` picks that Mesa's kgsl driver.
2. `MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0` makes programs wait for their own GPU work before they hand a
   picture to the desktop. Without it KWin showed Firefox's old frames now and then. Under XFCE the same
   variable made OpenGL programs fail, with an Xwayland that had no GPU buffers yet.
3. `DMD_VA_BO_SYNC=0` switches off a cache flush in that Mesa. With the flush on, every program under KWin
   got every second refresh. The flush is there for that Mesa's video bridge, and video through the bridge
   was not tried with it off.

What each variable changed, in numbers, is in
[Devices](DEVICES.md#the-guests-mesa-settings-measured).

### Mali and PowerVR: VirGL

1. Install the Termux app and run Droidspaces' setup script in it, as in
   [its one-time setup](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#one-time-setup-on-android).
   The Termux:X11 app is not needed for this: Droidspaces' app offers the VirGL toggle once Termux is
   installed, and starts the VirGL server on that toggle alone, apart from Termux:X11's.
2. Turn on
   [Configure VirGL 3D Acceleration](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Features.md#configure-virgl-3d-acceleration)
   (`--virgl` on Droidspaces' command line), leave Configure Termux:X11 off, and start the container.
3. Give your desktop `GALLIUM_DRIVER=virpipe`. Droidspaces writes it to `/run/droidspaces.env`, which login
   shells read. A desktop started some other way, like the systemd units above, needs it in its own
   environment, or `. /run/droidspaces.env` before it starts.
4. Check the renderer line: it reads `virgl (` and your GPU's name. If it stays `llvmpipe`, see
   [Droidspaces' VirGL notes](https://github.com/ravindu644/Droidspaces-OSS/blob/main/Documentation/Graphics-and-Audio.md#virgl).

### Mali, natively (advanced)

VirGL is not the end on a Mali. Community forks of PanVK, Mesa's Vulkan driver for Mali, talk to the phone's
own kernel driver, kbase, as Turnip talks to an Adreno's, and Zink runs OpenGL on top of them. Plasma runs that
way under Zygone on the Galaxy A16: see [dragging a window](DEVICES.md#dragging-a-window).

These are not steps for a stock phone. The forks are months old and unreviewed, and on the A16 it took a
patched kbase in the kernel, `vgem` for a render node, and a build of one fork. The research, the A16's notes
and its kernel patches are in [mali-container-gpu](https://github.com/ravindu644/mali-container-gpu).

If you do: settings in one desktop's systemd drop-in reach that desktop only. On the Galaxy S10, Plasma Mobile
glitched on Debian's own Mesa until its unit got the same drop-in as Plasma's.

### Did it work

- **The renderer line names the GPU,** not `llvmpipe`.
- **3D runs faster.** `glmark2` (package `glmark2-x11`, for Xwayland) or `glmark2-wayland` (package
  `glmark2-wayland`) shows it in its heavier scenes. On the Galaxy A16 under XFCE, VirGL against llvmpipe:
  44 against 8 fps in `refract`, 21 against 3 in `terrain`, and about the same in the simple `build`. See
  [Devices](DEVICES.md#the-guests-gpu-is-the-guests-business).
- **`es2gears_wayland` says little.** It is light enough for the CPU to draw it fast too: about 100 frames a
  second on llvmpipe on that Galaxy M55. Trust the renderer line.

---

Previous: [Getting started](INSTALL.md) | Next: [Touch, mouse and keyboard](INPUT.md)
