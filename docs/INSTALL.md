# Getting started

From a rooted phone to a Linux desktop on its own screen. This page is for a first run. What each desktop
needs is on [Desktops](DESKTOPS.md), and every command is in the [command line reference](USAGE.md).

## What you need

- **A rooted Android phone,** Android 10 or newer, with a touchscreen and a Volume Down key.
  `zygone check` tests all of that. The phones it ran on so far, four Samsung ones, are in
  [Devices](DEVICES.md).
- **A Linux guest on the phone.** A guest is a whole Linux system in a folder: a
  [Droidspaces](https://github.com/ravindu644/Droidspaces-OSS) container, or a chroot.
- **A desktop installed in that guest.** One that speaks Wayland, or an X11 desktop together with Xwayland.
- **A computer with `adb`,** to copy one file to the phone.

Android 10 is enough for all of it. A few parts need more, and without them Zygone goes on without that part:

| Part | Needs | Without it |
|---|---|---|
| The menu's brightness while Android's UI is on | Android 12 | The row reads "-". During `--takeover` it works from Android 10 |
| Each picture waits until the screen took the one before | Android 12 | A desktop faster than the screen draws pictures that are never shown |
| Android's touch boost, a faster CPU under a finger | Android 11, and a phone maker that ships the newer power service | No boost. The Galaxy A01 has none |
| The volume keys on the desktop's own volume, without `--takeover` | `/dev/uinput` and a Linux kernel 4.5 or newer | The keys stay Android's, and the two volumes stack |
| The GPU held fast while the desktop is in use | A MediaTek, Snapdragon or Exynos GPU: `zygone check` names it | The GPU's own pace. On the Galaxy A16 a dragged window went 52 frames a second against 85: see [Devices](DEVICES.md#dragging-a-window) |

## Install

Zygone is one program, `zygone`, shipped as a Magisk and KernelSU module that puts it on the PATH. It
installs no app and no service.

1. **Get the zip,** `zygone-vVERSION-COMMIT.zip`, from the
   [releases page](https://github.com/ravindu644/zygone/releases). `SHA256SUMS` on the same page has its
   checksum.

2. **Install it** in Magisk or KernelSU as a module, from the zip, and reboot. It keeps the program this
   phone's kernel runs: the 64-bit one for a 64-bit kernel, also when Android is 32-bit, or the 32-bit ARM
   one for a 32-bit kernel, which was built but has not run on a phone yet. KernelSU puts a module's
   programs in `/system/bin` only through a metamodule that mounts them, such as
   [meta-magic_mount-rs](https://github.com/Tools-cx-app/meta-magic_mount-rs): install one first.

   Then open a root shell, with `adb shell` and `su`, or in a terminal app on the phone. Every command but
   `zygone help` needs root. `zygone` leaves the terminal app's groups, so it outlives the app, also when
   `--takeover` stops it.

   **By hand,** without a module manager: unzip the zip. Its `bin/zygone` is the 64-bit program and
   `bin/zygone-armhf` the 32-bit one. Copy the one you need to `/data/local/tmp`, not to `/data/local/zygone`,
   which is the folder Zygone keeps its settings in, and use it from there as `./zygone`:

   ```
   adb push bin/zygone /data/local/tmp/
   adb shell
   su
   cd /data/local/tmp
   chmod 755 zygone
   ```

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
   zygone check
   ```

   Each line starts with `ok` or `FAIL`. With no `FAIL`, go on. What each line means is under
   [check](USAGE.md#check).

4. **Show Clawd.** He is Zygone's own small test program:

   ```
   zygone clawd
   ```

   Clawd walks, hops and blinks on the phone's screen for 15 seconds. Then Android's screen is back. Volume
   Down ends him sooner. If you see him, the phone's side works.

## The first desktop

1. **Start your container** in Droidspaces. With a chroot there is nothing to start.

2. **Start Zygone for it,** in the root shell on the phone:

   ```
   zygone start -n "Debian 13"           # a Droidspaces container, by its name
   zygone start --root /data/debian      # or a chroot, by its folder
   ```

   It prints this and goes to the background:

   ```
   waiting for a guest. In it, run:  . /run/zygone/env
   then start a Wayland desktop, or Xwayland.
   ```

3. **Start the desktop,** in a shell inside the guest:

   ```
   . /run/zygone/env
   ```

   Then start your desktop the way its distribution starts it. [Desktops](DESKTOPS.md) has what was learned
   about XFCE, Plasma, Plasma Mobile and Phosh.

4. **Look at the phone.** Its screen switches over with the desktop's first picture, and touches go to the
   desktop.

5. **Back to Android:** tap the bar on the screen's right edge, then More, then Return. Or hold
   Volume Down for 5 seconds. The desktop waits, and `zygone show` brings it back. `zygone stop` ends it all.

Android runs on underneath the whole time: apps go on, and notifications make sounds. To give the phone to
Linux alone, read [Takeover](TAKEOVER.md).

## Uninstall

Run `zygone stop`, then remove the module in Magisk or KernelSU and reboot. That also removes
`/data/local/zygone`, its log and its settings. Installed by hand:

```
zygone stop
rm /data/local/tmp/zygone
rm -r /data/local/zygone      # its log, and the mouse and touchpad settings
```

In the guest, Zygone makes only `/run/zygone`, and removes it when a `start` without `--takeover` ends.
Files that you added to the guest yourself, such as the one for [sound](SOUND.md), stay until you delete them.

---

Next: [Desktops](DESKTOPS.md)
