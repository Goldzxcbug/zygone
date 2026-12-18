# Roadmap

Top to bottom. A milestone ends with its gate: the checks pass, it ran on the phones named, and **Ravindu saw
it on the panel**.

## 0. Foundation

- [x] Layout, Makefile for four platforms, pinned submodules, licence
- [x] `AGENTS.md`, architecture, device table, research
- [x] Tests on a fake panel, with and without sanitizers
- [ ] Build in a clean Debian 13, with a setup script, and the same in CI
- [ ] Gate: a fresh clone builds everything with one command, on this laptop and in Debian 13

## 1. The socket

- [x] Wayland server with shared memory buffers, windows, popups, subsurfaces, touch
- [x] `check`, `clawd`, `start`, `stop`, `status`
- [x] The socket inside unprivileged containers, SELinux enforcing
- [x] The panel stays on while a guest is shown
- [x] `--takeover` on the A16 and the A01, and the way back
- [x] `start` with a guest that connects later, and the panel going back when it leaves
- [x] Volume Down, on the A16
- [x] The way back without a crash of `system_server`, and without RescueParty counting it. Traced on the A16; the A01 is next.
- [x] Wi-Fi for the guest during `--takeover`: the container boots into an empty network and runs NetworkManager
- [x] The way back when the container stops under a running desktop
- [x] The way back when nobody asks for it, on the A16: `zygone` killed, the screen process killed, and 90 seconds
      without a desktop
- [x] The way back after logging out of XFCE
- [ ] The way back after the cable is pulled
- [x] Stand-ins for the services that others wait for, from the moment that Android stops
- [ ] Gate: Clawd from a container on the A16 and the A01, each with and without Android, and on the S10
      with Android running

## 2. Real desktops, unpatched

- [ ] XFCE through the guest's own Xwayland. It works on the A16, with touch. The A01 is next.
- [ ] `wp_viewporter`, which Xwayland asks for before it accepts `-fullscreen`
- [ ] Plasma, drawn on the CPU
- [ ] Whatever stock clients turn out to need: a pointer, a clipboard, a scale
- [ ] Gate: from distribution packages only, XFCE and Plasma on the A16, XFCE on the A01 with `--takeover`,
      one desktop on the S10, and one from a plain chroot

## 3. Daily use

- [x] The power key turns the panel off and on during `--takeover`
- [x] USB mouse, plugged in while the desktop runs
- [x] USB keyboard, the same way: a Galaxy S10 that acted as one
- [x] The desktop starts below the camera notch, on the A16
- [x] Sound, through a pipe and `audioserver`. Heard on the A16 during `--takeover`.
- [x] The volume keys. Volume Down held for 5 seconds leaves a takeover.
- [ ] Guest crashes, reconnects, logging out and in again
- [ ] Gate: 30 minutes of use on the A16, and Android comes back after killing `zygone`, the screen process,
      the guest's program and the container, and after pulling the cable

## 4. GPU buffers, on the Galaxy M14

- [x] `linux-dmabuf`, shown without a copy where the phone takes it, and else read by the CPU
- [x] Waits for the guest's GPU, although Adreno's kernel driver gives nobody a fence and nested KWin only flushes
- [x] Gate: Plasma with stock KWin on the GPU. It names `FD610`, the OpenGL driver for that chip. Turnip is Vulkan.
- [ ] The same on the Galaxy A16, S10 and A01: which of them take the guest's memory?
- [ ] OpenGL programs inside Xwayland, with Xwayland on the GPU

## 5. Version 1.0

- [ ] README, usage and troubleshooting pages, releases from CI
- [ ] Gate: someone follows the README on a phone with nothing prepared

## After 1.0

Droidspaces ships the binary and shows a button. Rotation. Scales that are not whole numbers.
