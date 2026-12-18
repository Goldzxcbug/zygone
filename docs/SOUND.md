# Sound

How a program in the guest plays sound out of the phone. It works with and without `--takeover`. Zygone has
a speaker only, and no microphone.

## The pipe

`/run/zygone/speaker` in the guest is a pipe. Zygone makes it with the Wayland socket. What is written into
it comes out of the phone: 48000 Hz, stereo, signed 16 bit, little endian.

## PulseAudio

Put this file into the guest. PulseAudio then has an output named `phone` and uses it:

```
# /etc/pulse/default.pa.d/zygone.pa
.ifexists /run/zygone/speaker
load-module module-pipe-sink file=/run/zygone/speaker sink_name=phone format=s16le rate=48000 channels=2
set-default-sink phone
.endif
```

PulseAudio does not start by itself for root.

## How loud

The volume keys change how loud the phone is, like in Android. During `--takeover` Zygone does that itself:
Volume Up is louder, and a short press of Volume Down is quieter.

## Plasma's volume applet finds no device

The applet says "No output or input devices found" with this setup. A pipe is a virtual device to it, and it
hides those. "Show virtual devices" in the applet's menu brings the phone back. Sound plays either way.

## Where it was heard

On the Galaxy A16, S10 and M14 during `--takeover`, from PulseAudio, with a YouTube video on the A16 and
the M14. The table is in [Devices](DEVICES.md).

---

Previous: [Touch, mouse and keyboard](INPUT.md) | Next: [Takeover](TAKEOVER.md)
