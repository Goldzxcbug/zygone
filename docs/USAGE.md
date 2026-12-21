# Command line reference

Every command and option of `zygone`. For a first run, read [Getting started](INSTALL.md) instead.

The module installs `zygone` as `/data/local/zygone/bin/zygone`. That folder is not on the PATH, so type
the whole path, or `cd` there and type `./zygone`. Every command but `help` needs root on the phone. Most of
the time nobody types any of it: the module starts the daemon at boot, and a container's desktop connects by
itself.

```
zygone check                    can this phone do it? changes nothing
zygone daemon [-f]              makes the screen's socket and pipes in /data/local/zygone/guest
                                and shows any desktop that connects. The module runs it at boot
zygone takeover [-n NAME]       Android's UI stops, and the desktop gets the phone. -n NAME
                                starts that container, or restarts it, with the folder bound in
zygone clawd [SECONDS]          shows Clawd, the test program, 15 seconds at first
zygone show                     shows the desktop again after Back to Android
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
| `-n NAME`, `--name=NAME` | For `takeover` only: the Droidspaces container to start, by its name. |
| `-f`, `--foreground` | For `daemon` only: stay in the foreground and print the messages. |
| `-h`, `--help` | The same as `zygone help`. |

## Commands

| Command | What it does |
|---|---|
| [`check`](#check) | Tells whether this phone can do it. |
| [`daemon`](#daemon) | Makes the socket and the pipes, and shows any desktop that connects. |
| [`takeover`](#takeover) | Stops Android's UI, and starts a container if one is named. |
| [`clawd`](#clawd) | Shows Zygone's own test program. |
| [`mouse`](#mouse) | Sets the mouse's speed. |
| [`touchpad`](#touchpad) | Makes the touchscreen a touchpad, or a touchscreen again. |
| [`rotate`](#rotate) | Turns the picture, for holding the phone sideways or upside down. |
| [`scale`](#scale) | Shows the picture larger or smaller, in any step. |
| [`show`](#show) | Shows the desktop again after Back to Android. |
| [`stop`](#stop) | Ends the daemon. |
| [`status`](#status) | Tells whether the daemon runs. |
| `help` | Prints the text above. `zygone` with no command does the same. |

## How it works

- **The daemon** is the `zygone` that runs in the background, started by the module at boot. It keeps the
  screen's socket and two pipes in its own folder, `/data/local/zygone/guest`.
- **A container sees that folder** when it is bound to `/run/zygone` in it, with a bind mount in its
  Droidspaces settings: see [Desktops](DESKTOPS.md#give-the-container-the-screen). Its desktop connects to
  `/run/zygone/wayland-0`. Zygone never enters a container. A container that restarts gets the same folder
  again, so its desktop comes back by itself. A chroot gets it the same way: bind the folder to the chroot's
  own `/run/zygone`.
- **One container's desktop is shown at a time.** The first program that connects decides whose the screen
  is, by its PID namespace: every Droidspaces container has its own, and the phone and its chroots share one.
  More programs from the same place are shown too. A program from anywhere else is refused, with a line in the
  log, until the last program of the first is gone. Sound has no such rule: anyone may play.
- **A visit** begins with the first picture of a program that connected. The phone's screen and touchscreen
  are the desktop's from then on. A desktop that connects is shown at once, over Android's UI.
- **A visit ends** when no window has been there for 2 seconds, or on `zygone stop`, and during a takeover also
  on Back to Android in the menu or Volume Down held for 5 seconds. The screen and the touchscreen go back to
  Android. During a takeover a desktop has 10 seconds without a window. A program that connects while no
  window is there gets that time again, so a desktop that restarts is shown.
- **Without a takeover**, Back to Android or Volume Down held for 5 seconds only hides the desktop: Android's
  screen, touchscreen and keys are its own again, and the desktop stays connected and waits. [`zygone
  show`](#show) shows it again as it was. While it is shown a short press of a volume key is the desktop's
  volume, and Android's media volume waits at its top. See [Sound](SOUND.md#how-loud).
- **After a takeover of a desktop that was already shown ends on Volume Down,** nobody can connect for 5
  seconds, so a desktop that restarts itself does not take the screen right back.
- **One daemon runs at a time.** `zygone daemon` while one runs says `already running, pid N`, and the
  commands below talk to the one that runs.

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

`takeover` and `clawd` test the first three must-haves again every time, before anything else, and stop with
one line for each that is missing, such as `Zygone needs Android 10 or newer, and this is Android 9 (API 28)`.
`daemon` tests Android's version and `app_process` only, since at boot SurfaceFlinger is not there yet. The
daemon tests SurfaceFlinger when a desktop connects, and its log says when it is missing.

## daemon

```
zygone daemon        # goes to the background once its files are there
zygone daemon -f     # stays in the foreground and prints its messages
```

The module's boot script runs it at every boot, and [Getting started](INSTALL.md#the-daemon-at-boot) tells
how to read how that went. Run it by hand after `zygone stop`, or when Zygone was put on the phone without
the module.

It makes the folder `/data/local/zygone/guest` if it is not there, and in it the socket `wayland-0`, the pipes
`speaker` and `control`, and the file `env`. The socket gets its name last, after the rest is in place, so a
desktop that starts the moment it appears finds everything. Then any desktop that connects is shown.

Without `-f` the command waits until the files are there, prints `running, pid N, log in
/data/local/zygone/log`, and returns 0. If they could not be made, it prints why and returns 1. From then on
the messages go to `/data/local/zygone/log`, which starts empty each time.

## takeover

```
zygone takeover                   # Android's UI stops, for the desktop shown or the next one
zygone takeover -n "Debian 13"    # and Debian 13 starts, or restarts if it runs
```

It asks the running daemon, and starts the daemon first if none runs. Android's UI stops, every open app
closes, and Zygone's start screen shows until a desktop does. It prints the daemon's answer: `taking over`,
`taking over for NAME`, or `taking over, for the desktop that is shown`, and returns 0. Or a line that starts
with `refused:` and says why, and returns 1:

- `refused: a takeover runs already`.
- `refused: another guest's desktop is shown, end it first`: `-n` names another container than the one whose
  desktop is shown. Log out of that desktop, or hold Volume Down, first.
- `refused: there is no container 'NAME'`: write the name as Droidspaces shows it, in quotes if it has a space.
- `refused: it is not safe now, see /data/local/zygone/log`: Android's crash guard has acted lately. See
  [Troubleshooting](TROUBLESHOOTING.md#messages-from-zygone).

With `-n` Droidspaces starts the container with Zygone's folder bound to `/run/zygone` (its `-B` option), or
stops it first if it runs. Droidspaces keeps the bind in the container's settings, so it is given once. Without
`-n` nothing is started: the desktop that is shown, or the next one to connect, gets the phone.

The takeover ends on Volume Down held for 5 seconds, Back to Android in the menu, `zygone stop`, or a log
out. The container it started is stopped, Android comes back, and the daemon goes on as before. Everything
else about it is on [Takeover](TAKEOVER.md).

## clawd

```
zygone clawd              # 15 seconds
zygone clawd 60           # 60 seconds
```

Clawd is an ordinary Wayland program that walks, hops and blinks. He tests the whole path without a desktop.
He connects to the daemon's socket as any program of the phone would, and the daemon is started first if none
runs. It keeps running after him. `clawd` stays in the foreground and ends with him. While a container's
desktop is shown he is refused, since the phone is another guest.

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

Shows the desktop again after Back to Android without a takeover: the same desktop, as it was, with the
touchscreen. It does nothing while the desktop is shown or during a takeover. With no daemon running it says
`zygone is not running`.

## stop

```
zygone stop
```

Ends the daemon and waits until it is gone, for up to 60 seconds. During a takeover that stops the container
it started and brings Android back. The socket and the pipes go, and the folder stays, so a container's bind
mount still finds it. It prints `stopped`, or `not running` if there was none. The module starts the daemon
again at the next boot, and `zygone daemon` does now.

## status

```
zygone status
```

Prints `running, pid N, log in /data/local/zygone/log`, or `not running`.

## Examples

```
zygone check                          # first, on a new phone
zygone clawd 10                       # Clawd for 10 seconds
zygone status                         # does the daemon run?
zygone daemon -f                      # the daemon, with its messages on the terminal
zygone takeover -n "Debian 13"        # the phone as a Linux computer
zygone touchpad on                    # for a desktop made for a mouse
zygone mouse 60                       # a slower mouse
zygone stop
```

## Where things are

On the phone, in `/data/local/zygone`:

| File | What it is |
|---|---|
| `bin/zygone` | The program, put there by the module. |
| `guest/` | The folder a container sees as `/run/zygone`. Made once, and never removed by the daemon. |
| `log` | The daemon's messages since it last went to the background. |
| `boot.log`, `boot.err` | What the module's boot script did at the last boot, and what `zygone daemon` said to it. |
| `lock` | Held while the daemon runs. It holds the process id. |
| `request`, `answer` | What `zygone takeover` asked the daemon, and its answer. |
| `mouse`, `touchpad`, `turn`, `zoom` | What `zygone mouse`, `touchpad`, `rotate` and `scale` kept, or the guest's `control` pipe. |
| `zygone.jar`, `libzygone.so` | The screen process, unpacked at each start of the daemon and removed at its end. |

In `/data/local/zygone/guest`, which a container with the bind mount sees as `/run/zygone`:

| File | What it is |
|---|---|
| `wayland-0` | The Wayland socket. Any user of the guest may connect. |
| `env` | A shell file that sets `WAYLAND_DISPLAY` to the socket, by the guest's path: `export WAYLAND_DISPLAY=/run/zygone/wayland-0`. |
| `speaker` | A pipe for sound. See [Sound](SOUND.md). |
| `control` | A pipe for settings. See [From inside the guest](#from-inside-the-guest). |

## Exit codes

| Code | Meaning |
|---|---|
| 0 | Done. For `status`: the daemon runs. For `daemon`: it runs now, also when it ran already. For `check`: everything Zygone must have is there. |
| 1 | It failed, or `zygone` is not root. For `status`: none runs. For `takeover`: the daemon refused, and the line says why. For `check`, `daemon`, `takeover` and `clawd`: something Zygone must have is missing. |
| 2 | The command line was wrong: one line says what, and names the closest command or option for a typo. |

---

Previous: [Takeover](TAKEOVER.md) | Next: [Troubleshooting](TROUBLESHOOTING.md)
