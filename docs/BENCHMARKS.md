# Benchmarks

Why a benchmark score inside a desktop (vkmark, glmark2) tells you little under Zygone, or under any other app
that shows a Linux desktop on Android, and what to measure instead. What each phone did is on
[Devices](DEVICES.md), and the guest settings behind it on [Desktops](DESKTOPS.md).

The honest take: a score inside a desktop depends on the environment and the configuration (the Mesa build,
the KWin version, the session, the desktop's size, the flags). It decides nothing, and this page names no winner
between Zygone, Anland and DroidDeck. The numbers below show why.

## What a score inside a desktop measures

vkmark draws in mailbox mode unless you pass `-p` (vkmark `src/options.cpp`, "default: mailbox"). In that mode
it draws a new frame as soon as it has a free buffer, and it counts every frame it drew. A buffer is free again
when the desktop's compositor hands it back. The compositor shows one frame per refresh of the panel, so at
2,000 or 8,000 frames a second nearly every frame is replaced before anyone sees it.

So inside a desktop the score is how fast the compositor (KWin, for Plasma) turns round each frame: the GPU
signals that vkmark's frame is drawn, KWin wakes, takes the frame and hands the old buffer back. It is not the
GPU's speed, and it says nothing about how smooth the desktop is.

On the POCO F6 below, on 21 December 2026, vkmark scored about 8k straight on Zygone's socket and about 2k
inside Plasma: the same GPU and the same panel. All this is read from vkmark's and Mesa's code; glmark2's code
was not read.

## The POCO F6 night, 20 to 21 December 2026

A tester, SS, ran vkmark on a POCO F6 (Adreno 735, HyperOS 3.0.2, Android 16) in three apps. Each app ran
its own Mesa, KWin, flags and desktop size, so the table is not a ranking:

| Where vkmark ran | Score |
|---|---|
| Straight on Zygone's socket, no desktop | about 8k |
| Inside Plasma under Zygone | about 2k |
| Inside Anland's Plasma | about 3k |
| Inside DroidDeck's Plasma | about 3.5k |

Anland and DroidDeck are Android apps that also run Linux desktops. What the investigation found:

- **The POCO copied every picture then.** Its mapper refused the guest's memory, so Zygone copied each frame.
  The GPU was 27 % busy at a held 900 MHz, and changing the resolution changed nothing (`findings.md`, 21 Dec).
  Removing that copy did not move the score.
- **KWin was waiting on the GPU, once per frame.** A trace on the POCO showed KWin's main thread woken about
  785 times a second by the GPU driver's event thread (`kgsl-events`), and vkmark asleep 47 % of the time.
- **DroidDeck ran a smaller desktop.** SS's DroidDeck session was 1,600x720, from the `env` shown in their
  screen recording; DroidDeck's default is 1,280x720. Under Zygone, Plasma covered the whole panel. A smaller
  desktop leaves KWin less to draw per refresh.
- **DroidDeck's KWin draws differently.** It runs on Zink over DroidDeck's own Turnip, DD-Turnip 1.8.0, and its
  app installs under AnTuTu's package name, which a vendor may boost. Neither was proven to be the cause.

## Anland skips KWin's wait for the GPU

Anland's KWin for Plasma is patched. When `ANLAND_SKIP_IMPLICIT_SYNC_WAIT=1` is set, KWin no longer waits for a
client's GPU work to finish before it takes the client's buffer. Anland's own start scripts always set it. The
patch is in Anland's tags 5.20 to 5.24 and in its `main` branch (`457a396`).

What it does to vkmark: KWin takes each frame and hands the old buffer back at once, so vkmark gets its buffers
back sooner and counts more frames. Not one more frame reaches the panel. How much of the 2k against 3k it
explains was not measured.

Why it is unsafe:

- **On Adreno with kgsl, nothing else orders the work.** Anland's KWin draws with Mesa's freedreno GL driver on
  kgsl, Qualcomm's GPU driver. That driver ignores the fences that would make KWin's drawing wait for the
  client's. With KWin's wait gone, KWin can read a buffer the client's GPU is still drawing. This follows from
  the code; a torn or half-drawn frame was not seen on a phone.
- **In general,** a compositor that shows a buffer before the GPU is done with it shows a half-drawn or old
  frame now and then. The same kind of shortcut on the client's side was seen: on the Galaxy M14, without
  `MESA_DRI3_DISABLE_PRESENT_WAIT_FENCE=0`, KWin showed Firefox's old frames, a frame counter going back 4 times
  in 400 frames ([Devices](DEVICES.md)).

Its frame counts mislead too. On the Galaxy M14, 18 December 2026, Anland 5.24's counter and SurfaceFlinger
both said 88 to 89 fps while the shell drew 32: Anland sends a picture every refresh, changed or not.

## DroidDeck keeps the wait

DroidDeck's KWin is stock KWin with four small patches. They touch input scaling, picking the render node,
scroll events and dma-buf feedback. None touches the code where KWin waits for a client's GPU work, hands
buffers back, or paces frames. Its Mesa settings (`MESA_NO_ERROR`, `ZINK_DESCRIPTORS=lazy`, `TU_DEBUG=sysmem`)
are not sync settings. Its KWin waits for each frame like Zygone's KWin does.

## The Galaxy M14: no winner

Galaxy M14 (Snapdragon 680, Adreno 610), Debian 13, Plasma, `vkmark -b cube -b clear` inside the desktop, 21
December 2026:

| KWin draws with | Score |
|---|---|
| Zygone, lfdevs' Mesa, the kgsl GL driver | about 5,400 in a fast session |
| Zygone, Zink on Turnip | about 1,000 |
| Zygone, Zink on DD-Turnip 1.8.0 | about 510 |
| DroidDeck 0.8.0085's own desktop, Zink on DD-Turnip 1.8.0 | 1,865, 1,939 and 1,926 in one session |

Zygone's own number on the same phone moves more than the gap to DroidDeck. Its Plasma sessions that settled
near 2,000 scored 1,864 to 1,931, and its fast sessions 5,048 to 6,595 (next section). DroidDeck's one session
sits inside that range. Neither app beat the other: the score followed the session and the configuration, not
the app. SS's POCO numbers and these do not compare either: different GPU, different panel.

## One setup, a different score each session

On the M14, on 21 December 2026, the same Plasma, the same Mesa and the same vkmark landed at about 900, 1,200,
2,000, 5,000 or 6,500, and stayed there until Plasma restarted. Two runs within one session differed by about
3 %, and scale 100 against 150 made no difference beyond that.

- **The GPU itself got slower per job,** with its clock held at 1,114.8 MHz. vkmark's GPU work took 152 µs a
  batch in a fast session and 687 to 751 µs in a slow one. KWin's slowed by the same factor, so it is GPU-wide.
  Why is not proven; a lower memory bus vote and a different buffer layout are the suspects.
- **A cache flush in lfdevs' Mesa** took 29 to 55 % of KWin's main thread when `DMD_VA_BO_SYNC=0` was missing.
  Setting it gave fast sessions of 6,000 to 6,600, but slow sessions still came.
- **CPU cores are not the cause.** Moving vkmark and KWin onto the big cores in a slow session took it from
  about 1,200 to about 1,450. vkmark was waiting on the GPU.

Slow sessions also showed fewer frames on Zygone's layer per run: 1,389 to 1,546 against 1,730 to 1,790. The
score fell to a seventh, the frames you see by about a sixth.

## What to measure instead

### Frames on Zygone's layers

SurfaceFlinger counts the frames it showed on each layer. As root on the phone:

```
dumpsys SurfaceFlinger --timestats -enable -clear
# use the desktop for 10 to 20 seconds
dumpsys SurfaceFlinger --timestats -dump > /data/local/tmp/ts.txt
dumpsys SurfaceFlinger --timestats -disable -clear
```

In the dump, find `layerName = zygone picture` (a GPU desktop shown without a copy) or `zygone pixels`
(copied pictures). `totalFrames` divided by the seconds is the frame rate you saw. `droppedFrames` stays 0 when
a picture is replaced before it is shown, so it does not count those.

Do not use `dumpsys SurfaceFlinger --latency` for this. It gives zeros for the picture layer on Android 15, and
it keeps only 127 frames, 1.4 s at 90 Hz.

Zygone sends a picture only when the desktop drew a new one, so its count is real frames. Anland's is not
(above).

### Frame pacing

The same dump has a `present2present` histogram for each layer. The share of frames that sit in the bucket of
one refresh (11 ms at 90 Hz) is how smooth it looked. On the Galaxy S10, 20 December 2026, in the drag test
below, the copy gave 57.1 to 58.1 fps with 95 to 97 % of frames one refresh apart. A build that drew the
desktop with the GPU instead gave 42.7 to 45.3 fps with 60 to 68 %.

### The drag test

Drag a Dolphin window round in a circle for 6 seconds, twice, and read the frames and pacing above. Go round,
not back and forth, and turn KWin's window snapping off: a finger stops at both ends, and KWin holds a window
at its snap zones, so no new frame is due there.

| Phone, date, desktop | Frames a second | One refresh apart |
|---|---|---|
| Galaxy S10, 21 December 2026, Debian 13 Plasma, 60 Hz | 57.4 to 59.7 | 96 to 100 % |
| Galaxy A16, 19 December 2026, Plasma 6.3.6 on PanVK and Zink, 90 Hz | 84.5 and 86.2 | 93 and 96 % |
| Galaxy M14, 18 December 2026, Plasma 6.3.6, 90 Hz | 77 to 85 | 84 to 95 % |

A dragged window measures the desktop, not the programs in it. On the M14, KWin moved a window at 84 to 88 fps
while every client under it got 45. Count a client's own frames too.

### CPU and GPU load

A copy shows up here first. On the M14, 21 December 2026, glmark2 in Plasma under KWin 6.8.4: Zygone's screen
process was at 98 % of a core while it copied, and 28 % without the copy, for over three times the frames.

- **Copy or not:** `adb logcat -s zygone` has a line that begins with "the desktop is shown" or "the desktop is
  copied". It says whether a GPU desktop is shown without a copy, and why not.
- **The screen process:** `top -H` as root gives each thread's share of a core. Zygone's screen runs in an
  `app_process`.
- **The GPU on Adreno:** `/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage` and `clock_mhz`. On the Galaxy S10's
  Mali, `/sys/kernel/gpu/gpu_busy`.

### Look at the panel

Logs are not proof. On the night Zygone began, SurfaceFlinger reported 90 fps over a black panel three times.
On the A16, 21 December 2026, Plasma composited a black panel while it ran. Watch the panel, or check a
screenshot's pixels. A screenshot is drawn by SurfaceFlinger's GPU, so it can look right while the panel shows
wrong colours: on the A16, 21 December 2026, a layer came out red on the panel, seen only in a video.

## If you run a benchmark anyway

- Run the same command each time. A score from `vkmark -b cube -b clear` and one from a full run are not the
  same test.
- Restart the desktop a few times and give the range, not one number.
- With `vkmark -p fifo`, vkmark also waits for the desktop's frame callbacks, which Mesa asks for only in that
  mode. Its score under Zygone in that mode was not measured.
- Check that the desktop is shown without a copy, and hold the GPU clock the same in both setups.

Even then, a score tells you about that one environment on that one day. To say which setup is better to use,
measure frames and pacing on the panel, as above, and look at it.

---

Previous: [Devices](DEVICES.md)
