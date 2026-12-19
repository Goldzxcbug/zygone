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

Zygone shows whatever pictures it is given, and the guest decides how they are drawn. A guest with no GPU
draws with its CPU, or through VirGL. A guest that has the phone's GPU may hand over the GPU's own pictures
(`linux-dmabuf`). Where one fills the screen and the phone takes it, it is shown without a copy.

That was tried on one phone, the Galaxy M14, whose GPU is an Adreno. The guest needs a Mesa with the kgsl
driver, [mesa-for-android-container](https://github.com/lfdevs/mesa-for-android-container), and three
variables in the environment of its desktop:

```
MESA_LOADER_DRIVER_OVERRIDE=kgsl
MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0
DMD_VA_BO_SYNC=0
```

1. `MESA_LOADER_DRIVER_OVERRIDE=kgsl` picks that driver.
2. `MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0` makes programs wait for their own GPU work before they hand a
   picture to the desktop. Without it KWin showed Firefox's old frames now and then. Under XFCE the same
   variable made OpenGL programs fail, with an Xwayland that had no GPU buffers yet.
3. `DMD_VA_BO_SYNC=0` switches off a cache flush in that Mesa. With the flush on, every program under KWin
   got every second refresh. The flush is there for that Mesa's video bridge, and video through the bridge
   was not tried with it off.

What each variable changed, in numbers, is in
[Devices](DEVICES.md#the-guests-mesa-settings-measured). On the other phones the guest's GPU pictures were
not tried.

---

Previous: [Getting started](INSTALL.md) | Next: [Touch, mouse and keyboard](INPUT.md)
