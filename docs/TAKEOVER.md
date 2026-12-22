# Takeover: the phone as a Linux computer

In a takeover Android goes away, the container boots, and its desktop has the screen, the touchscreen and
the network. Android comes back after it. Read [Getting started](INSTALL.md) first, and get a desktop
running with Android's UI on before you try this. As root on the phone:

```
/data/local/zygone/bin/zygone takeover -n "Debian 13"
```

The running daemon does it, and `takeover` starts the daemon first if none runs. Without `-n` nothing is
started: the desktop that is shown, or the next one to connect, gets the phone. Every answer it can give is
under [takeover](USAGE.md#takeover). With `-n` it is refused while another container's desktop is shown.

> [!WARNING]
> Every open app closes. There are no calls, notifications or mobile data until Android is back.

## What happens

Going in:

1. Android's UI and `netd`, Android's network service, stop.
2. Android's firewall and routing rules are emptied.
3. Zygone's start screen shows.
4. The container stops, if it runs, and boots with Zygone's folder bound to `/run/zygone`.
5. The start screen waits until the container's first window.

Coming out:

1. The desktop ends, Volume Down is held for 5 seconds, or `zygone stop` runs.
2. The container stops.
3. What it left in the network is emptied.
4. `netd` and Android start, and make their rules again. The daemon stays, and shows the next desktop that
   connects, as before.

Android asks for the PIN, pattern or password again afterwards, as after a restart: its UI did restart. The
Galaxy S10 said "Draw pattern after restart".

The start screen is black, with Zygone's name, a bar of the time that is left, "Starting" and the container's
name, and "Hold Volume Down to return to Android". When the desktop's connection ends during the takeover, the
same screen comes back saying "Waiting for" the container instead: whether it restarts or has shut down is not
Zygone's to know. If the container is not running again within 40 seconds, Android comes back; if it is, its
desktop has the splash's 90 seconds to show a window. A takeover without a container says
"Waiting for a desktop". It waits 90 seconds for a window. Then the screen is empty
for 10 more, the container is
stopped, and Android comes back: 107 seconds after the start in a test. After the last window closes, a
desktop has 10 seconds to show a new one.

## What the container needs

- **Host networking,** and no user namespace. It runs the Wi-Fi itself, for example with NetworkManager.
  Trust it: its root can change the phone's whole network. Without host networking `zygone` warns that
  nothing joins a network while Android is gone.
- **[A desktop that starts at boot](DESKTOPS.md#the-units),** once `/run/zygone/wayland-0` is there. The
  desktop's units start it by themselves in a takeover too: Plasma came up during the container's boot on the
  Galaxy M14, 21 December 2026. The takeover adds the bind mount to the container's settings itself, if it is
  not there yet.
- **Network programs that stay off while Android is up.** NetworkManager and Android would fight over the
  Wi-Fi. This check tells them apart:

```
# /etc/systemd/system/NetworkManager.service.d/zygone.conf
[Service]
ExecCondition=/bin/sh -c "! ip rule | grep -q '^32000:.*unreachable'"
```

## Keys, touch and sound

The volume keys change the desktop's volume, and the power key turns the screen off and on.
There is no Android shell to type in, so a tap with three fingers switches the touchscreen to a touchpad and
back. See [Touch, mouse and keyboard](INPUT.md) and [Sound](SOUND.md).

## How Android comes back when something breaks

Tried on the Galaxy A16 on 18 December 2026:

- **`zygone` dies.** A watcher process outlives it and does every step of coming out. With `zygone` killed,
  Android was starting 5 seconds later.
- **The screen process dies.** `zygone` brings Android back itself. It was starting 4 seconds later.
- **The container shows no desktop.** The start screen leaves after 90 seconds, as above.
- **The guest reboots,** from its desktop or its shell. Zygone waits up to 40 seconds for the container's new
  init. The rebooted container gets the same folder through its bind mount, so its desktop connects to the
  socket that was there all along. The screen is black while the container is down, and holding Volume Down
  for 5 seconds leaves then too. With the socket made inside the guest, before 22 December 2026, Plasma Mobile
  was back 4 seconds after the reboot on the Galaxy M14, and XFCE in under 10 on the Galaxy A16.
- **The container stops under a running desktop.** Zygone waits 40 seconds for it, as for a reboot, and
  Android starts.
- **You log out of the desktop.** Logging out of XFCE ended Xwayland, then the container, and Android came
  back.

Wi-Fi goes down within two seconds of Android's UI ending. After the return Android joins it again by
itself, about 25 seconds after it starts, and up to 50 seconds later in one test.

## What keeps Android from taking this for a broken phone

Android has a guard named RescueParty. It counts starts of its main process, five in ten minutes, and answers
with a reboot. Its last step is a factory reset. A second guard rolls back the phone's system updates when a
system service has crashed five times.

- Zygone refuses a takeover when RescueParty has already acted on this phone. On Android 14 and older it says
  to reboot first. From Android 15 RescueParty keeps its count in `/metadata/watchdog/mitigation_count.txt`,
  and for an hour after it acted two starts are enough for its next step. Zygone reads that file as Android
  does and refuses within that hour, and also when it cannot read the file.
- On the way back Zygone sets the count of starts to 0, because this start is not a crash.
- While Android is gone, a stand-in answers for two of its services, so that nobody waits for them. Without
  it the sound service crashed, and the Galaxy S10 drew 3 frames in 14 seconds.
- When a service crashed anyway, Zygone clears the second guard's flag on the way back. Android 10 makes that
  flag read-only (`ro.init.updatable_crashing`), so there it stays until the phone reboots. No phone with
  Android 10 was tried.

Both guards acted on the Galaxy A16 while Zygone was being written, before these steps were there: a reboot
on 17 December 2026, and a rollback of about 30 Google Play system modules on 18 December 2026.

---

Previous: [Sound](SOUND.md) | Next: [Command line reference](USAGE.md)
