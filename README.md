<img src="docs/resources/readme/hero.jpg" alt="Zygone: KDE Plasma on a Galaxy A16 and a Galaxy S10, drawn by Zygone on the phones' own screens" width="100%">

<p align="center"><sub>KDE Plasma on a Galaxy A16 (front) and a Galaxy S10, both drawn by Zygone. The card on each screen is Zygone's own menu.</sub></p>

[![Latest release](https://img.shields.io/github/v/release/ravindu644/zygone?label=Release&style=for-the-badge)](https://github.com/ravindu644/zygone/releases/latest)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg?style=for-the-badge)](./LICENSE)

# Zygone

Zygone turns a rooted Android phone's screen into a Wayland socket. It puts one standard socket into a
Linux container or chroot on the phone. Start any desktop there, and it appears on the phone's own screen,
with touch. Back to Android in its menu, or Volume Down held, brings Android back. Without a takeover the
desktop waits, and `zygone show` brings it back as it was.

- **Any desktop, unpatched.** Stock XFCE through Xwayland, Plasma, Plasma Mobile and Phosh ran so far, from a
  [Droidspaces](https://github.com/ravindu644/Droidspaces-OSS) container. Zygone turns and scales the picture
  itself, from a menu on the screen's edge that also sets the brightness, so a desktop needs no rotation or
  odd scale of its own.
- **One file, no app.** The picture goes to the screen through Android's own display service, so Zygone has
  no display driver code and installs no app.
- **Touch, mouse, keyboard and sound.** The touchscreen can be a laptop's touchpad for desktops made for a
  mouse, a USB mouse or keyboard can be plugged in, and sound comes out of the phone, with the volume keys on
  the desktop's own volume.
- **The phone as a Linux computer.** With `--takeover` Android stops, the container boots with the phone's
  network to itself, and Android comes back after it.
- **A way back.** `zygone check` changes nothing, Volume Down held always gets Android back, and a watcher brings
  Android back if `zygone` dies during a takeover.

## How it works

Think of how a GSI puts pictures on the screen. One Android system image runs on old phones with a
framebuffer and on new phones with DRM, because it never opens either. SurfaceFlinger hands its layers to
the vendor's composer service, and that service owns the display device. Zygone stands where an app would,
and lets the vendor do the hard part:

1. **Picture.** `zygone` puts a Wayland socket, `/run/zygone/wayland-0`, into the guest. Behind it, a small
   Wayland server runs as Android's system user in `app_process`, the way Android starts its own Java
   programs, and gives each frame to SurfaceFlinger as a layer. The vendor's composer puts it on the panel,
   as it does an app's.
2. **Touch and keys.** `zygone` reads the touchscreen and the phone's keys from the kernel, in `/dev/input`,
   and takes the touchscreen and the volume keys from Android while the guest is shown. The server sends touches to the desktop
   as Wayland touch, or as a touchpad's pointer. Volume Down held gives everything back.
3. **Sound.** The guest gets a pipe, `/run/zygone/speaker`. PulseAudio writes into it, and the server plays it
   through Android's AAudio.
4. **Takeover.** `--takeover` stops `zygote`, and with it Android's apps and `system_server`. SurfaceFlinger
   and the composer keep running, so the panel stays the vendor's to drive.

So the same file runs on all four phones it was tried on ([Devices](docs/DEVICES.md) has the rest):

| Phone | Kernel display driver | Composer service |
|---|---|---|
| Galaxy A16 5G, MediaTek | DRM | AIDL composer3 |
| Galaxy M14, Snapdragon | DRM | not recorded |
| Galaxy S10, Exynos | framebuffer | HIDL 2.2 |
| Galaxy A01, 32-bit Android | framebuffer | HIDL 2.1 |

- **"SurfaceFlinger still needs the kernel's display node."** It does, and it has it. Zygone never opens
  `/dev/dri/card0` or `/dev/graphics/fb0`: SurfaceFlinger and the composer keep them the whole time.
- **"Taking the display over reboots MediaTek phones."** Zygone does not take the display device over. It
  stops Android's apps and keeps Android's display stack, and the A16 is a MediaTek Dimensity phone.
- **"Is it Halium?"** No. Halium loads Android's vendor libraries into a Linux system through libhybris.
  Zygone loads nothing of Android into the guest: the guest runs stock packages, and Android stays as it is.

## Get started

1. Have a rooted phone with Android 10 or newer, and a Linux guest on it with a desktop installed: a
   Droidspaces container or a chroot. A few parts need Android 11 or 12: see
   [what you need](docs/INSTALL.md#what-you-need).
2. Put `zygone` on the phone: `aarch64/zygone` from the tarball on the
   [releases page](https://github.com/ravindu644/zygone/releases), or `output/zygone` built with `make`.
   Copy it to `/data/local/tmp`, with `adb push zygone /data/local/tmp/`, and not to `/data/local/zygone`,
   which is the folder Zygone keeps its settings in. Then ask it as root, in `/data/local/tmp`:

   ```
   ./zygone check   # can this phone do it? changes nothing
   ./zygone clawd   # shows Clawd, the test program, for 15 seconds
   ```

3. Start it for your guest, and then the desktop inside the guest. The guest here is a
   [Droidspaces](https://github.com/ravindu644/Droidspaces-OSS) container named `Debian 13`, and it must be
   running. With `--takeover` it may be stopped, as Zygone boots it then:

   ```
   ./zygone start -n "Debian 13"   # on the phone, as root. Waits for a desktop
   . /run/zygone/env               # in the guest. Then start a Wayland desktop, or Xwayland
   ```

Every step, and the build, is in [Getting started](docs/INSTALL.md). To give the phone to Linux alone, read
[Takeover](docs/TAKEOVER.md).

> [!WARNING]
> Early work, seen on four Samsung phones so far. `--takeover` stops Android: every open app closes, and
> there are no calls, notifications or mobile data until it is back.

## Documentation

| Page | What it covers |
|------|----------------|
| [Getting started](docs/INSTALL.md) | What you need, the install, Clawd, and the first desktop. |
| [Desktops](docs/DESKTOPS.md) | What a desktop gets, and what XFCE, Plasma, Phosh and the GPU needed in the guest. |
| [Touch, mouse and keyboard](docs/INPUT.md) | Touchpad mode and its gestures, the mouse's speed, and the phone's keys. |
| [Sound](docs/SOUND.md) | The pipe to the phone's speaker, and PulseAudio on it. |
| [Takeover](docs/TAKEOVER.md) | The phone as a Linux computer, without Android, and the way back. |
| [Command line reference](docs/USAGE.md) | Every command and option, the files, and the exit codes. |
| [Troubleshooting](docs/TROUBLESHOOTING.md) | Messages and symptoms, each with its cause and fix. |
| [Devices](docs/DEVICES.md) | What ran on which phone, and what was measured. |

For developers: [architecture](docs/ARCHITECTURE.md), [roadmap](ROADMAP.md), [findings](findings.md),
[toolchains](TOOLCHAINS.md), the [research](docs/research/README.md) behind the design, and
[AGENTS.md](AGENTS.md) for the build, the tests and the rules.

## Credits

- [Wayland](https://gitlab.freedesktop.org/wayland/wayland), whose libwayland the server is built on, under
  the MIT license.
- [wayland-protocols](https://gitlab.freedesktop.org/wayland/wayland-protocols), the xdg-shell, linux-dmabuf
  and presentation-time protocols, under the MIT license.
- [libffi](https://github.com/libffi/libffi), which libwayland needs, under the MIT license.
- [Cantarell](https://gitlab.gnome.org/GNOME/cantarell-fonts), the splash's and the menu's font, under the
  [SIL Open Font License](src/clawd/OFL-Cantarell.txt).
- The Android robot is reproduced or modified from work created and shared by Google and used according to
  terms described in the Creative Commons 3.0 Attribution License. Its head is the menu's way back to Android.

## License

[GNU General Public License v3.0 or later](./LICENSE). Copyright (C) 2026
[ravindu644](https://github.com/ravindu644).
