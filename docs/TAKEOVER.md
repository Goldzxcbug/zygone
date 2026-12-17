# The phone as a Linux computer: `--takeover`

```
zygone start -t -n "Debian 13"
```

Android goes away, the container boots, and its desktop has the screen, the touchscreen and the network.
Every open app closes. There are no calls, notifications or mobile data until Android is back.

| Going in | Coming out |
|---|---|
| 1. The container stops, if it runs | 1. The desktop ends, or Volume Down |
| 2. Android's UI and `netd` stop | 2. The container stops |
| 3. Android's firewall and routing rules are emptied | 3. What it left in the network is emptied |
| 4. The container boots | 4. `netd` and Android start, and make their rules again |
| 5. Clawd waits until its first window | |

The floor under Clawd is the time that is left. A container that shows nothing within 90 seconds is stopped, and
Android comes back. After the last window closes, a desktop has 10 seconds to show a new one. If `zygone` itself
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

A chroot (`--root`) has nothing that Zygone could boot. Android then stops with the guest's first picture.
