# Findings

Small problems seen and not fixed yet, one line each. Delete a line with the commit that fixes it.

- `take_over()` always sleeps 1 second for the panel to come back. Waiting for SurfaceFlinger itself would be shorter and surer.
- The watchdog feeding in `takeover.c` has never run: none of the phones here keeps one open.
- `wm size` and `dumpsys` take a moment, so a guest waits before its first picture. Not measured.
- Xwayland 24.1.6 says "missing viewport support in the compositor, ignoring fullscreen". It still fills the panel, because every window is told to.
- A Droidspaces container in NAT mode loses its internet after Android's UI stops and starts on the A16. Its rules stay intact. `net.ipv4.ip_forward` reads 1, but `net.ipv4.conf.<interface>.forwarding` is 0 on every interface, so the kernel drops the packets before any rule. Writing 1 over 1 does nothing. Writing 0 and then 1 brings it back. A trace showed why: the restarted `netd` writes 0 while several route monitors write 1, 1148 times in 8 ms, and the kernel's `devinet_sysctl_forward` stores the value before it has the lock. The fix belongs in Droidspaces' route monitor, which reads only `ip_forward`.
- Xwayland shows vsynced programs at about 60 fps on any panel when it copies their picture: `TIMER_LEN_COPY` is 17 ms in `xwayland-present.c`. Zygone's own client reached 89.5 fps on the same 90 Hz panel.
- Holding a finger on XFCE's desktop opens no menu. Zygone sends touch and no mouse buttons.
- Stopping and starting only `zygote` makes the new `system_server` crash once: `netd` still remembers the old one and answers `UnsupportedOperationException: Already called by AID_SYSTEM`. Android's own `start` restarts `netd` too, and now `--takeover` does. Until 17 December 2026 every return crashed once, unseen behind the boot logo. With the fix, one traced return on the A16 had no crash, and RescueParty's count stayed at 1.
- RescueParty counts starts of `system_server`, five in ten minutes, and does not know that ours are on purpose. With the crash above, each takeover counted twice. It rebooted the A16 on 17 December 2026 (`reboot,rescueparty`, level 4 of 5, where 5 is a factory reset). Nothing was lost.
- Wi-Fi is off during `--takeover`. `wpa_supplicant` ends and `wlan0` goes down within two seconds of `system_server` ending, and it connects again about 25 seconds after Android starts. A guest has no Wi-Fi meanwhile.
