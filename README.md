# Zygone

**A rooted Android phone's screen as a Wayland socket.** Zygone puts a standard Wayland socket into a Linux
container or chroot. Run any desktop there, and it appears on the phone's own screen, with touch. No app, no
patched packages in the guest, and no display driver code.

> [!WARNING]
> Early work. Seen on four phones so far: XFCE through a stock Xwayland, stock Plasma and Plasma Mobile, with
> and without Android's UI. The table of what ran where is in the second link. See [ROADMAP.md](ROADMAP.md) and [docs/DEVICES.md](docs/DEVICES.md).

```
zygone check                  # can this phone do it? changes nothing
zygone clawd                  # shows Clawd for 15 seconds
zygone start -n "Debian 13"   # puts the socket into a Droidspaces container and waits
```

In the guest, `. /run/zygone/env` and start a Wayland desktop, or Xwayland for an X11 one. The phone switches
over with the first picture. Volume Down brings Android back. With
`--takeover` it has to be held for 5 seconds. `zygone touchpad on`, or a tap with three fingers, makes the
touchscreen a laptop's touchpad for desktops made for a mouse.

With `--takeover`, Android stops, the container boots with the phone's network to itself, and Android comes back
after it. It closes every open app. See [docs/TAKEOVER.md](docs/TAKEOVER.md).

## Build

```
git clone --recurse-submodules <this repository>
make          # output/zygone
make check    # tests, on your own machine
```

## Documents

| Page | What it is |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | how it works, and why not some other way |
| [docs/TAKEOVER.md](docs/TAKEOVER.md) | the phone as a Linux computer, without Android |
| [docs/DEVICES.md](docs/DEVICES.md) | what ran on which phone |
| [docs/research/](docs/research/README.md) | the tests and sources behind the design |
| [TOOLCHAINS.md](TOOLCHAINS.md) | what it is built with |

GPL-3.0-or-later.
