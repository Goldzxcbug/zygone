# Troubleshooting

What you see, why, and what to do. The first part is messages that `zygone` prints, taken from its source.
The rest was seen on a phone.

Look at the log first. A `start` that went to the background writes to `/data/local/zygone/log`, and
`zygone start -f` prints the same on the terminal.

## Messages from zygone

**`zygone needs root`**

Every command but `help` needs root. Run it in a root shell: `su` first.

**`zygone is already running, see 'zygone status'`**

One `zygone` runs at a time. `zygone stop` ends the other one.

**`the container 'NAME' is not running`**

`zygone start -n NAME` puts the socket into a running container. Start the container in Droidspaces first,
and write its name as Droidspaces shows it, in quotes if it has a space. Only `start -t -n` boots it itself.

**`cannot read the screen's size from 'wm size'. Is Android running?`**

Zygone asks Android for the screen's size, so Android's UI has to be up when `zygone` starts.

**`no touch: there is no touchscreen, or no Volume Down key to get it back with`**

The desktop is shown, without touch. Zygone only takes a touchscreen that it can give back on Volume Down.
`zygone check` shows the same under `touch`.

**`Android's UI stays on: RescueParty has already acted on this phone, and its next step can be a factory
reset. Reboot the phone first.`**

Android's guard against crash loops has already acted on this phone. Zygone will not stop Android's UI
then. Reboot the phone and try again. See
[Takeover](TAKEOVER.md#what-keeps-android-from-taking-this-for-a-broken-phone).

**`Android's UI stays on: Android's crash recovery acted on this phone within the last hour of uptime, and two
more starts of its UI would take its next step, which can be a factory reset. Try again an hour after that.`**

Android 15 and newer. Its guard acted less than an hour of uptime ago, and until that hour has passed it takes
its next step after two starts instead of five. Leave the phone on and try again later: a reboot starts the
hour over.

**`Android's UI stays on: whether Android's crash recovery acted lately is not known here, see above.`**

Zygone could not read `/metadata/watchdog/mitigation_count.txt`, and the line above it says why. It refuses
rather than guess.

**`warning: 'NAME' has no host networking. Nothing joins a network for it while Android is gone.`**

During a takeover the container has to run the Wi-Fi itself. Set its network mode to host in Droidspaces.
See [what the container needs](TAKEOVER.md#what-the-container-needs).

**`the container 'NAME' did not start`**

During a takeover Droidspaces did not start the container, or took more than 40 seconds. Android comes
back. Start the container by hand with Android's UI on, and read what Droidspaces says.

## The screen

**The desktop is gone after Back to Android.**

Without `--takeover` it only waits: `zygone show` brings it back as it was.

**The desktop does not come back right after a takeover ended on Volume Down.**

After that nobody can connect for 5 seconds. Restart the desktop's unit after that. `zygone status` tells
whether `zygone` still waits.

**XFCE has the wrong size, 1280x960.**

It saved the size Xwayland has for a moment at its start as its display setting, and used it from then on.
Delete `~/.config/xfce4/xfconf/xfce-perchannel-xml/displays.xml` in the guest.

**Plasma is squeezed, or touches land in the wrong place.**

A nested KWin 6.3.6 draws its own rotation squeezed and does not turn touches, and with a scale like 1.5
it reads touches in other units than it draws. Set Plasma back from a terminal in the desktop, where a
touch may not reach the settings any more:

```
kscreen-doctor output.1.rotation.normal output.1.scale.2
```

Then turn or size the picture with [Zygone's menu](INPUT.md#zygones-menu), the bar on the screen's edge,
or with [`zygone rotate`](USAGE.md#rotate) and [`zygone scale`](USAGE.md#scale).

**Programs under Plasma get half the frames, or Firefox shows old frames now and then.**

Seen on the Galaxy M14 with the GPU. Two variables for the guest's Mesa fix them. See
[Adreno on Desktops](DESKTOPS.md#adreno-turnip).

**An X11 OpenGL program on an Adreno ends with `X error: 11`, or crashes.**

It draws with the kgsl driver of lfdevs' Mesa. `glxinfo` names the GPU and prints
`xcb_dri3_pixmap_from_buffer[s] failed` and `X error: 11`; `glxgears` crashes. That Mesa marks its pictures with a
number only Termux:X11 knows, and Xwayland refuses them. Seen on the Galaxy M14, 21 December 2026, and reported
from a Galaxy M55. Reported to lfdevs as
[#142](https://github.com/lfdevs/mesa-for-android-container/issues/142). What to do until it is fixed:
[X11 programs on an Adreno](DESKTOPS.md#adreno-turnip).

**Plasma on Zink has no animations.**

KWin turns its animations off when it thinks it draws on the CPU. Three causes were found, 21 December 2026:

- **Zink found no GPU.** It looks for the Vulkan device of the display node Zygone names, and Turnip on kgsl has
  none, so KWin draws on the CPU. Its support information names `llvmpipe`. Seen on the Galaxy M14 with
  Debian 13. `MESA_VK_DEVICE_SELECT_FORCE_DEFAULT_DEVICE_DRI3=1` fixes it, see
  [Adreno on Desktops](DESKTOPS.md#adreno-turnip).
- **Turnip did not load, on Arch.** lfdevs' Turnip needs `libdisplay-info.so.3`, and Arch has `.so.4`, so KWin
  draws on `llvmpipe`. Seen on the M14, and reported from a Galaxy M55. Reported to lfdevs as
  [#143](https://github.com/lfdevs/mesa-for-android-container/issues/143).
- **KWin 6.8 and later asks EGL.** It turns animations off when the EGL device is a software one. lfdevs' Mesa
  gives every Zink display the software device, also on a GPU, so the support information names the GPU and
  there are still no animations. Seen on the Galaxy S10's Mali with the Mali Mesa fork, which did the same.
  The fork's
  [7dda980](https://github.com/ravindu644/mesa-for-android-container/commit/7dda9804f08795913192dfd437631c93a0de01b9)
  fixes it. Reported to lfdevs as [#144](https://github.com/lfdevs/mesa-for-android-container/issues/144).

**Plasma Mobile, or another desktop, glitches on a Mali phone while Plasma is fine.**

A systemd drop-in sets its variables for one unit only. A desktop's unit without its own drop-in does not draw
with Zink on PanVK. Seen on the Galaxy S10, 21 December 2026: Plasma Mobile glitched and Zygone's copies took
over 100 ms, until its unit got a copy of Plasma's drop-in. Give each desktop's unit its own. See
[Mali on Desktops](DESKTOPS.md#mali-natively-advanced).

**Two desktops start at once.**

Two desktops' path units were enabled. Each one starts its desktop when Zygone's socket comes. Enable one, see
[Switch desktops](DESKTOPS.md#switch-desktops).

**Plasma on a Mali draws black, and its journal fills with `MESA: error: ZINK: vkCreateSemaphore failed
(VK_ERROR_INVALID_EXTERNAL_HANDLE)`.**

The line comes from the guest's Zink on PanVK. Seen on the Galaxy A16, 21 December 2026: 68,732 such lines, with
the patched kbase and vgem loaded. It worked on 20 December at 23:10. The cause is not known. vkcube straight on
Zygone showed a real picture there.

**A program goes fullscreen, and the desktop goes black.**

KWin 6.3 and 6.4 hand Zygone a fullscreen client's buffer as it is, even in a format Zygone does not offer, such as
vkmark's XBGR16161616F or a compressed (UBWC) Adreno buffer. The Wayland protocol (linux-dmabuf v4) says such a
buffer ends the connection, so Zygone ends KWin's (`outputlayer.cpp:88` in KWin 6.3.6). KWin 6.5 fixed it
(`compositor.cpp:403`). Debian 13 has KWin 6.3.6.

**Plasma's wallpaper stays cut after a turn and a change of scale.**

Seen once on the Galaxy A16, 21 December 2026: the wallpaper stayed 1080 pixels wide. KWin's own screenshot
showed the same cut, so it is the guest's, not Zygone's.

## Touch and the mouse

**A finger held on XFCE's desktop opens no menu.**

Plain touch has no mouse buttons. Switch to touchpad mode with `zygone touchpad on` or a tap with three
fingers, and tap with two fingers for the right button. See [Touch, mouse and keyboard](INPUT.md).

**The desktop's settings for the mouse's speed do nothing.**

A desktop inside Zygone cannot read the mouse itself. Use `zygone mouse PERCENT`.

## Sound

**Plasma's volume applet says "No output or input devices found".**

Sound plays anyway. "Show virtual devices" in the applet's menu shows the phone. See
[Sound](SOUND.md#plasmas-volume-applet-finds-no-device).

**No sound, and the desktop runs as root.**

PulseAudio does not start by itself for root. The desktop's units start it with their `ExecStartPre` line: see
[Sound](SOUND.md#pulseaudio).

**YouTube in Firefox stops after about a minute with "Something went wrong. Refresh or try again later".**

Seen in a container whose timezone was UTC. With the phone's own timezone it played on. It looked like a
sound problem and was not one.

## Network

**The container has no Wi-Fi during a takeover.**

Wi-Fi goes down with Android's UI, and the container has to bring it up itself. It needs host networking and
its own network program, for example NetworkManager. See
[what the container needs](TAKEOVER.md#what-the-container-needs). Droidspaces' `post_extract_fixes.sh` skips
NetworkManager, dhcpcd, resolved and networkd in a container with host networking. In the test that worked,
NetworkManager was installed after the container was made.

**Docker does not start in a container with host networking: `iptables -N DOCKER` fails with "No
chain/target/match by that name".**

That happens while Android runs: its firewall rules name files that the container does not have. During a
takeover those rules are emptied, and Docker 26.1.5 started on the Galaxy A16.

**A Droidspaces container in NAT mode has no internet after Android's UI came back.**

Seen on the Galaxy A16. `net.ipv4.conf.<interface>.forwarding` was 0 on every interface, although
`net.ipv4.ip_forward` read 1. Writing 0 and then 1 into `ip_forward` brought it back. The cause is in
[findings.md](../findings.md).

## The cable

**The laptop does not see the phone after the cable was plugged in again during a takeover.**

Use adb over Wi-Fi instead: `adb tcpip 5555` before the takeover, and the guest joins the Wi-Fi.

**`adb` says "device not found" right after Android's UI came back.**

Android sets up USB again when it starts, and adb drops once. Try again a moment later.

---

Previous: [Command line reference](USAGE.md) | Next: [Devices](DEVICES.md)
