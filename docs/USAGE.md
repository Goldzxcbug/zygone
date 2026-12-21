# Command line reference

Every command and option of `zygone`. For a first run, read [Getting started](INSTALL.md) instead.

`zygone` is one file, on the PATH once the module is installed. Put on the phone by hand, it is
`/data/local/tmp/zygone`, or wherever you put it. Every command but `help` needs root on the phone.

```
zygone check                    can this phone do it? changes nothing
zygone start -n NAME            for a running Droidspaces container
zygone start -t -n NAME         Android stops, NAME boots, and back after it
zygone start --root DIR         for a chroot or any other root folder
zygone clawd [-n NAME] [SECS]   shows Clawd, from inside NAME if given
zygone show                     shows the guest again after Back to Android
zygone mouse PERCENT            its speed, 10 to 1000, 150 at first
zygone touchpad on|off          the touchscreen moves the mouse. Or tap it
                                with three fingers
zygone rotate 0|90|180|270      turns the picture clockwise; the desktop
                                sees a panel of that shape
zygone scale PERCENT            shows the picture larger, 50 to 300, 100
                                at first. Below 100, smaller and sharper
zygone stop | status | help
```

| Option | Meaning |
|---|---|
| `-n NAME`, `--name NAME` | A Droidspaces container, by its name. |
| `-r DIR`, `--root DIR` | A chroot, or any folder that is a system's root. Not together with `-n`. |
| `-t`, `--takeover` | Stop Android's UI while the guest is shown. Open apps close. |
| `-f`, `--foreground` | Do not go to the background. |
| `-h`, `--help` | The same as `zygone help`. |

## Commands

| Command | What it does |
|---|---|
| [`check`](#check) | Tells whether this phone can do it. |
| [`start`](#start) | Puts the socket into a guest and waits for a desktop. |
| [`clawd`](#clawd) | Shows Zygone's own test program. |
| [`mouse`](#mouse) | Sets the mouse's speed. |
| [`touchpad`](#touchpad) | Makes the touchscreen a touchpad, or a touchscreen again. |
| [`rotate`](#rotate) | Turns the picture, for holding the phone sideways or upside down. |
| [`scale`](#scale) | Shows the picture larger or smaller, in any step. |
| [`show`](#show) | Shows the guest again after Back to Android. |
| [`stop`](#stop) | Ends a running `zygone`. |
| [`status`](#status) | Tells whether one runs. |
| `help` | Prints the text above. `zygone` with no command does the same. |

## How it works

- **The guest** is the Linux system that gets the screen: a Droidspaces container (`-n`) or a root folder
  (`--root`).
- **The socket** is `/run/zygone/wayland-0` inside the guest. A Wayland program that connects to it is shown
  on the phone's screen.
- **A visit** begins with the first picture of a program in the guest. The phone's screen and touchscreen
  are the guest's from then on.
- **A visit ends** when no window has been there for 2 seconds, or on `zygone stop`, and during a takeover also
  on Back to Android in the menu or Volume Down held for 5 seconds. The screen and the touchscreen go back to
  Android. In a container that `--takeover` booted a desktop has 10 seconds without a window. A program that
  connects while no window is there gets that time again, so a desktop that restarts is shown.
- **Without a takeover**, Back to Android or Volume Down held for 5 seconds only hides the guest: Android's
  screen, touchscreen and keys are its own again, and the desktop stays connected and waits. [`zygone
  show`](#show) shows it again as it was. While it is shown a short press of a volume key is the desktop's
  volume, and Android's media volume waits at its top. See [Sound](SOUND.md#how-loud).
- **After a takeover ends on Volume Down** nobody can connect for 5 seconds, so a desktop that restarts itself
  does not take the screen right back.
- **One `zygone` runs at a time.** A second `start` or `clawd` says `zygone is already running, see 'zygone
  status'`.

## check

```
zygone check
```

Reads only, and prints three groups, each line with a ✓ or a ✗ and, under a ✗, what it means:

| Group | Lines |
|---|---|
| **Must have** | `Android 10 or newer`, `SurfaceFlinger` (Android's screen service runs), `app_process` (`/system/bin/app_process`, where Zygone's screen process runs), and `Screen size`, read with `wm size`. Without one of them Zygone does not start. |
| **Recommended** | `Touchscreen and Volume Down`, `Android 12 or newer`, `Touch boost`, `uinput on Linux 4.5 or newer`, and `GPU floor` (see [Architecture](ARCHITECTURE.md#the-gpus-clock)). Zygone runs without them, with less: [Getting started](INSTALL.md#what-you-need) says what each one costs. |
| **This phone** | The model, the kernel, whether the kernel's display side is `DRM` or `framebuffer`, how the backlight is set, and whether Droidspaces is installed in `/data/local/Droidspaces`. |

`start` and `clawd` test the first three must-haves again every time, before anything else, and stop with one
line for each that is missing, such as `Zygone needs Android 10 or newer, and this is Android 9 (API 28)`.

## start

```
zygone start -n NAME          # a running Droidspaces container
zygone start --root DIR       # a chroot or any other root folder
zygone start -t -n NAME       # Android stops, NAME boots, and Android comes back after it
zygone start -t --root DIR    # Android stops with the guest's first picture
```

`start` needs `-n` or `--root`. It makes the socket, the sound pipe and the `env` file in the guest, and goes
to the background. A desktop whose [units](DESKTOPS.md#the-units) are set up starts by itself then. From then
on its messages go to `/data/local/zygone/log`, which starts empty at every `start`. With `-f` it stays in the
foreground and prints them.

Without `-t` it waits for one visit after another until `zygone stop`. The container has to run already:
otherwise it says `the container 'NAME' is not running`.

With `-t -n` the container is stopped first if it runs, and booted again once Android is gone. `zygone` ends
by itself after that one visit. With `-t --root` nothing is booted, and it goes on waiting. The takeover
is on [Takeover](TAKEOVER.md).

## clawd

```
zygone clawd              # 15 seconds
zygone clawd 60           # 60 seconds
zygone clawd -n NAME      # from inside the running container NAME
zygone clawd -t           # with Android's UI stopped meanwhile
```

Clawd is an ordinary Wayland program that walks, hops and blinks. He tests the whole path without a desktop.
With `-n` or `--root` he runs inside that guest, as a desktop would. `clawd` always stays in the foreground
and ends with him.

## mouse

```
zygone mouse 60
```

The mouse's speed in percent, from 10 to 1000. It is 150 until you set it. The number is kept, and a running
visit gets it at once. It also sets how fast one finger moves the mouse in touchpad mode. See
[Touch, mouse and keyboard](INPUT.md).

## touchpad

```
zygone touchpad on
zygone touchpad off
```

Whether the touchscreen moves the mouse, as a laptop's touchpad does. The choice is kept, and a running
visit gets it at once. The gestures are on [Touch, mouse and keyboard](INPUT.md#the-touchscreen-as-a-touchpad).

## rotate

```
zygone rotate 90       # the phone held turned left, as Android's landscape
zygone rotate 270      # turned right
zygone rotate 180      # upside down
zygone rotate 0        # upright again
```

Zygone turns the picture itself, clockwise by that many degrees, and the desktop sees a panel of the turned
shape: 2141x1080 instead of 1080x2141 on a Galaxy S10 5G. Touch is turned the same way, so a finger lands where
it is on the glass. The choice is kept, and a running visit turns at once: XFCE laid itself out again and took
taps in the right places at each turn on the S10. Leave the desktop's own rotation setting alone; see
[Desktops](DESKTOPS.md#plasma-and-plasma-mobile).

## scale

```
zygone scale 150       # everything 1.5 times as large
zygone scale 75        # smaller, and sharper: the desktop gets more pixels than the glass
zygone scale 100       # as it is drawn
```

The desktop sees a panel of the glass's size divided by the scale, and Zygone shows it stretched over the
glass, so a finger still lands where it is. Any step from 50 to 300 works, where most desktops on Zygone take
only whole scales. With a desktop's own 200 % and `zygone scale 75`, it looks like 150 % with sharp text. The
choice is kept, and a running visit changes at once, together with [`rotate`](#rotate). Seen on the Galaxy
S10 5G with XFCE at 75, 100 and 150, taps included.

## From inside the guest

The four settings above, the screen's brightness, and the camera area are also in [Zygone's menu](INPUT.md#zygones-menu), behind the bar on the screen's edge. From a terminal in the desktop, with no root and no `adb`, write one line into the pipe
`/run/zygone/control`:

```
echo "touchpad on" > /run/zygone/control       # or off
echo "mouse 60" > /run/zygone/control
echo "rotate 90" > /run/zygone/control
echo "scale 150" > /run/zygone/control
echo "brightness 70" > /run/zygone/control     # 1 to 100, as Android's slider
echo "cutout on" > /run/zygone/control         # the desktop gets the camera's strip, or off
```

Each line does what the command or the menu's row of the same name does, with the same numbers: the choice is kept, and a running
visit changes at once. A line written while `zygone` waits with nothing shown is read at the next visit. Anything
else, a wrong word or a number out of range, is ignored without a message. Any user of the guest may write
into it.

## show

```
zygone show
```

Shows the guest again after Back to Android without a takeover: the same desktop, as it was, with the
touchscreen. It does nothing while the guest is shown, during a takeover, or when `zygone` is not running.

## stop

```
zygone stop
```

Ends the running `zygone` and waits until it is gone, for up to 60 seconds. During a takeover that brings
Android back. It prints `stopped`, or `not running` if there was none.

## status

```
zygone status
```

Prints `running, pid N, log in /data/local/zygone/log`, or `not running`.

## Examples

```
zygone check                          # first, on a new phone
zygone clawd 10                       # Clawd for 10 seconds
zygone start -n "Debian 13"           # wait for a desktop in a running container
zygone start -f -n "Debian 13"        # the same, with the messages on the terminal
zygone start -t -n "Debian 13"        # the phone as a Linux computer
zygone touchpad on                    # for a desktop made for a mouse
zygone mouse 60                       # a slower mouse
zygone status
zygone stop
```

## Where things are

On the phone, in `/data/local/zygone`:

| File | What it is |
|---|---|
| `log` | The messages of the last `start` that went to the background. |
| `lock` | Held while `zygone` runs. It holds the process id. |
| `mouse`, `touchpad`, `turn`, `zoom` | What `zygone mouse`, `touchpad`, `rotate` and `scale` kept, or the guest's `control` pipe. |
| `zygone.jar`, `libzygone.so` | The screen process, unpacked at each start and removed at the end. |
| `root/` | Where Clawd's socket goes when no guest is named. |

In the guest, in `/run/zygone`:

| File | What it is |
|---|---|
| `wayland-0` | The Wayland socket. Any user of the guest may connect. |
| `env` | A shell file that sets `WAYLAND_DISPLAY` to the socket: `export WAYLAND_DISPLAY=/run/zygone/wayland-0`. |
| `speaker` | A pipe for sound. See [Sound](SOUND.md). |
| `control` | A pipe for settings. See [From inside the guest](#from-inside-the-guest). |

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Done. For `status`: one runs. For `check`: everything Zygone must have is there. |
| 1 | It failed, or `zygone` is not root. For `status`: none runs. For `check`, `start` and `clawd`: something Zygone must have is missing. |
| 2 | The command line was wrong: one line says what, and names the closest command or option for a typo. |

---

Previous: [Takeover](TAKEOVER.md) | Next: [Troubleshooting](TROUBLESHOOTING.md)
