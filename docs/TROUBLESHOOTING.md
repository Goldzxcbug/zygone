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

After that nobody can connect for 5 seconds. Start the desktop again after that. `zygone status` tells
whether `zygone` still waits.

**XFCE has the wrong size, 1280x960.**

It saved the size Xwayland has for a moment at its start as its display setting, and used it from then on.
Delete `~/.config/xfce4/xfconf/xfce-perchannel-xml/displays.xml` in the guest.

**The X11 desktop is 640x480, stretched over the screen.**

Xwayland was started with `-fullscreen`. Leave it out, or give the size with `-geometry`. See
[Desktops](DESKTOPS.md).

**Phosh takes most of a minute to start.**

Seen on the Galaxy M14, and fixed in the guest. See [Phosh](DESKTOPS.md#phosh).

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
[Drawing with the phone's GPU](DESKTOPS.md#drawing-with-the-phones-gpu).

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

PulseAudio does not start by itself for root.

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
