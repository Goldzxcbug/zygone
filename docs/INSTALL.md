# Getting started

From a rooted phone to a Linux desktop on its own screen. This page is for a first run. What each desktop
needs is on [Desktops](DESKTOPS.md), and every command is in the [command line reference](USAGE.md).

## What you need

- **A rooted Android phone,** Android 10 or newer, with a touchscreen and a Volume Down key.
  `zygone check` tests all of that. The phones it ran on so far, four Samsung ones, are in
  [Devices](DEVICES.md).
- **A [Droidspaces](https://github.com/ravindu644/Droidspaces-OSS) container that boots systemd.** It is a
  whole Linux system in a folder, with its own init. Its units start the desktop with Zygone: see
  [Desktops](DESKTOPS.md#the-units).
- **A desktop installed in that container.** One that speaks Wayland, or an X11 desktop together with Xwayland.

Android 10 is enough for all of it. A few parts need more, and without them Zygone goes on without that part:

| Part | Needs | Without it |
|---|---|---|
| The menu's brightness while Android's UI is on | Android 12 | The row reads "-". During a takeover it works from Android 10 |
| Each picture waits until the screen took the one before | Android 12 | A desktop faster than the screen draws pictures that are never shown |
| Android's touch boost, a faster CPU under a finger | Android 11, and a phone maker that ships the newer power service | No boost. The Galaxy A01 has none |
| The volume keys on the desktop's own volume, without a takeover | `/dev/uinput` and a Linux kernel 4.5 or newer | The keys stay Android's, and the two volumes stack |
| The GPU held fast while the desktop is in use | A MediaTek, Snapdragon or Exynos GPU: `zygone check` names it | The GPU's own pace. On the Galaxy A16 a dragged window went 52 frames a second against 85: see [Devices](DEVICES.md#dragging-a-window) |

## Install

Zygone is one program, `zygone`, shipped as a Magisk and KernelSU module. The module puts it in
`/data/local/zygone/bin/zygone` and starts its daemon at every boot. It installs no app, puts nothing in
`/system`, and needs no metamodule.

1. **Get the zip,** `zygone-vVERSION-COMMIT.zip`, from the
   [releases page](https://github.com/ravindu644/zygone/releases). `SHA256SUMS` on the same page has its
   checksum.

2. **Install it** in Magisk or KernelSU as a module, from the zip, and reboot. It keeps the program this
   phone's kernel runs: the 64-bit one for a 64-bit kernel, also when Android is 32-bit, or the 32-bit ARM
   one for a 32-bit kernel, which was built but has not run on a phone yet.

   `/data/local/zygone/bin` is not on the PATH. Nothing needs it there: the daemon runs by itself, and
   Droidspaces brings the desktops. To run a command yourself, open a root shell, with `adb shell` and `su`,
   or in a terminal app on the phone, and type the whole path. Every command but `zygone help` needs root.
   `zygone` leaves the terminal app's groups, so it outlives the app, also when a takeover stops it.

   **By hand,** without a module manager: unzip the zip. Its `bin/zygone` is the 64-bit program and
   `bin/zygone-armhf` the 32-bit one. Put the one you need where the module would, and start the daemon:

   ```
   adb push bin/zygone /data/local/tmp/
   adb shell
   su
   mkdir -p /data/local/zygone/bin
   mv /data/local/tmp/zygone /data/local/zygone/bin/zygone
   chmod 755 /data/local/zygone/bin/zygone
   /data/local/zygone/bin/zygone daemon
   ```

   Without the module nothing starts the daemon at boot: run the last line again after each one.

   **Or build it yourself:**

   ```
   git clone --recurse-submodules https://github.com/ravindu644/zygone
   cd zygone
   make          # output/zygone, for a 64-bit kernel
   make armhf    # output/zygone-armhf, for a 32-bit one
   make module   # both, as the module zip in output/
   ```

   What the build needs, and the script that installs it on Debian 13, is in
   [TOOLCHAINS.md](../TOOLCHAINS.md).

3. **Ask whether this phone can do it.** This changes nothing on the phone:

   ```
   /data/local/zygone/bin/zygone check
   ```

   Each line has a ✓ or a ✗. With no ✗ under MUST HAVE, go on. What each line means is under
   [check](USAGE.md#check).

4. **Show Clawd.** He is Zygone's own small test program:

   ```
   /data/local/zygone/bin/zygone clawd
   ```

   Clawd walks, hops and blinks on the phone's screen for 15 seconds. Then Android's screen is back. Volume
   Down ends him sooner. If you see him, the phone's side works.

## The daemon at boot

The module's boot script starts the daemon early in every boot, before Android's UI, and writes how it went
into the module's description in Magisk or KernelSU:

- **`🟢 Daemon running (PID N)`:** it runs, and its socket and pipes are in `/data/local/zygone/guest`.
- **`🔴 Not started:`** and the reason, such as `Zygone needs Android 10 or newer, and this is Android 9 (API
  28)`. See [Troubleshooting](TROUBLESHOOTING.md#the-module).
- **`⏳ Starting the daemon`:** the boot script did not finish. Its own log is `/data/local/zygone/boot.log`.

Droidspaces starts the containers set to run at boot only once Android has finished booting, so the daemon is
always there first.

## The first desktop

1. **Give the container the screen,** once: a bind mount of `/data/local/zygone/guest` to `/run/zygone` in its
   Droidspaces settings. [Desktops](DESKTOPS.md#give-the-container-the-screen) shows how.

2. **Set up the desktop's units** once, on [Desktops](DESKTOPS.md#the-units).

3. **Start the container** in Droidspaces, or restart it if it runs. The desktop comes up by itself during the
   container's boot.

4. **Look at the phone.** Its screen switches over with the desktop's first picture, and touches go to the
   desktop. From now on this happens whenever the container starts, also when Droidspaces starts it at boot.

5. **Back to Android:** tap the bar on the screen's right edge, then More, then Return. Or hold
   Volume Down for 5 seconds. The desktop waits, and `zygone show` brings it back. Logging out of the desktop
   gives Android back too, and the desktop stays down until the container or the daemon starts again.

Android runs on underneath the whole time: apps go on, and notifications make sounds. One container's desktop
is shown at a time: a second container's desktop waits until the first one is gone. To give the phone to
Linux alone, read [Takeover](TAKEOVER.md).

## Uninstall

Remove the module in Magisk or KernelSU and reboot. Its uninstall script ends the daemon and removes
`/data/local/zygone`: the program, its log, its settings and the folder for the containers. Installed by hand:

```
/data/local/zygone/bin/zygone stop
rm -r /data/local/zygone      # the program, its log, and the mouse and touchpad settings
```

Zygone puts nothing into a container. The bind mount stays in the container's settings until you delete it in
Droidspaces, and with the folder gone Droidspaces skips it at start with a warning. Files that you added to the
guest yourself, such as the desktop's units and the one for [sound](SOUND.md), stay until you delete them.

---

Next: [Desktops](DESKTOPS.md)
