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

While the desktop is shown, its own volume is the only one. Android's media volume on the speaker is held at
its top, so the desktop's 100 % is as loud as Android goes and never louder, and the volume keys change the
desktop's volume, which it shows. When Android's screen comes back, its media volume is what it was.

- Headphones keep Android's volume as well as the desktop's, since Android's hearing limit for them is in
  the part of Android that Zygone leaves alone.
- A desktop's setting to go past 100 %, such as Plasma's "Raise maximum volume", makes the sound louder in
  the desktop and can make it crackle.
- A phone without `/dev/uinput` cannot pass its power key on to Android while it takes the volume keys. There
  they stay Android's when Android's UI is on, and the two volumes stack.

## Plasma's volume applet finds no device

The applet says "No output or input devices found" with this setup. A pipe is a virtual device to it, and it
hides those. "Show virtual devices" in the applet's menu brings the phone back. Sound plays either way.

## Where it was heard

On the Galaxy A16, S10 and M14 during `--takeover`, from PulseAudio, with a YouTube video on the A16 and
the M14. The table is in [Devices](DEVICES.md).

---

Previous: [Touch, mouse and keyboard](INPUT.md) | Next: [Takeover](TAKEOVER.md)
