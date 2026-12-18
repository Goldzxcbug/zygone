# The phone as a Linux computer: `--takeover`

```
zygone start -t -n "Debian 13"
```

Android goes away, the container boots, and its desktop has the screen, the touchscreen and the network.
Every open app closes. There are no calls, notifications or mobile data until Android is back.

| Going in | Coming out |
|---|---|
| 1. The container stops, if it runs | 1. The desktop ends, or Volume Down is held for 5 seconds |
| 2. Android's UI and `netd` stop | 2. The container stops |
| 3. Android's firewall and routing rules are emptied | 3. What it left in the network is emptied |
| 4. The container boots | 4. `netd` and Android start, and make their rules again |
| 5. Clawd waits until its first window | |

The floor under Clawd is the time that is left. Clawd waits 90 seconds for a window. Then the panel is
empty for 10 more, the container is stopped, and Android comes back: 107 seconds after the start in a test. After the last window closes, a desktop has 10 seconds to show a new one. If `zygone` itself
dies, its watcher does the whole right column.

## What the container needs

- **Host networking,** and no user namespace. It runs the Wi-Fi itself, for example with NetworkManager. Trust
  it: its root can change the phone's whole network.
- **A desktop that starts at boot,** once `/run/zygone/wayland-0` is there.
- **Network programs that stay off while Android is up.** NetworkManager and Android would fight over the
  Wi-Fi. This check tells them apart:

```
# /etc/systemd/system/NetworkManager.service.d/zygone.conf
[Service]
ExecCondition=/bin/sh -c "! ip rule | grep -q '^32000:.*unreachable'"
```

## The mouse

A desktop cannot set its speed: it only hears where the pointer is, and Zygone decides that. On the phone, as root:

```
zygone mouse 60        # percent, at once, and from now on
```

## The touchscreen as a touchpad

A desktop made for a mouse has buttons too small for a finger. On the phone, as root:

```
zygone touchpad on     # or off. At once, and from now on
```

Or tap the screen with three fingers, which goes to plain touch and back for this visit. An on-screen keyboard
wants plain touch.

| Fingers | What they do |
|---|---|
| One, moving | the mouse, at the speed above |
| One, tap | left click |
| Two, tap | right click |
| Two, moving | scroll: what is under them goes with them |
| A tap, and a touch right after it | holds the left button until it lifts, to drag or select. Lifted at once: a double click |

`zygone mouse` on a running visit also tells it the kept touchpad setting again, so it can undo a three-finger tap.

## Sound

`/run/zygone/speaker` is a pipe. What is written into it comes out of the phone: 48000 Hz, stereo, signed 16 bit,
little endian. It is there without `--takeover` too. For PulseAudio:

```
# /etc/pulse/default.pa.d/zygone.pa
.ifexists /run/zygone/speaker
load-module module-pipe-sink file=/run/zygone/speaker sink_name=phone format=s16le rate=48000 channels=2
set-default-sink phone
.endif
```

PulseAudio does not start by itself for root. The volume keys change how loud the phone is, like in Android.

Plasma's volume applet says "No output or input devices found" with this: a pipe is a virtual device to it, and it
hides those. "Show virtual devices" in the applet's menu brings the phone back. Sound plays either way.

A chroot (`--root`) has nothing that Zygone could boot. Android then stops with the guest's first picture.
