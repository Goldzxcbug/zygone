[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-blue.svg?style=for-the-badge)](./LICENSE)

# Zygone

Zygone turns a rooted Android phone's screen into a Wayland socket. It puts one standard socket into a
Linux container or chroot on the phone. Start any desktop there, and it appears on the phone's own screen,
with touch. Volume Down brings Android back.

- **Any desktop, unpatched.** Stock XFCE through Xwayland, Plasma, Plasma Mobile and Phosh ran so far, from a
  [Droidspaces](https://github.com/ravindu644/Droidspaces-OSS) container.
- **One file, no app.** The picture goes to the screen through Android's own display service, so Zygone has
  no display driver code and installs no app.
- **Touch, mouse, keyboard and sound.** The touchscreen can be a laptop's touchpad for desktops made for a
  mouse, a USB mouse or keyboard can be plugged in, and sound comes out of the phone.
- **The phone as a Linux computer.** With `--takeover` Android stops, the container boots with the phone's
  network to itself, and Android comes back after it.
- **A way back.** `zygone check` changes nothing, Volume Down ends a visit, and a watcher brings
  Android back if `zygone` dies during a takeover.

## Get started

1. Have a rooted phone with Android 10 or newer, and a Linux guest on it with a desktop installed: a
   Droidspaces container or a chroot.
2. Put `zygone` on the phone: `zygone-aarch64` from the
   [releases page](https://github.com/ravindu644/zygone/releases), or `output/zygone` built with `make`.
   Then ask it as root:

   ```
   zygone check     # can this phone do it? changes nothing
   zygone clawd     # shows Clawd, the test program, for 15 seconds
   ```

3. Start it for your guest, and then the desktop inside the guest:

   ```
   zygone start -n "Debian 13"     # on the phone, as root. Waits for a desktop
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

## License

[GNU General Public License v3.0 or later](./LICENSE). Copyright (C) 2026
[ravindu644](https://github.com/ravindu644).
