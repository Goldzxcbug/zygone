# Findings

Small problems seen and not fixed yet, one line each. Delete a line with the commit that fixes it.

- `take_over()` always sleeps 1 second for the panel to come back. Waiting for SurfaceFlinger itself would be shorter and surer.
- The watchdog feeding in `takeover.c` has never run: none of the phones here keeps one open.
- `wm size` and `dumpsys` take a moment, so a guest waits before its first picture. Not measured.
- Xwayland 24.1.6 says "missing viewport support in the compositor, ignoring fullscreen". It still fills the panel, because every window is told to.
- A Droidspaces container in NAT mode loses its internet after Android's UI stops and starts on the A16. Its rules stay intact. `net.ipv4.ip_forward` reads 1, but `net.ipv4.conf.<interface>.forwarding` is 0 on every interface, so the kernel drops the packets before any rule. Writing 1 over 1 does nothing. Writing 0 and then 1 brings it back. What leaves it in that state is not known. The fix belongs in Droidspaces' route monitor, which reads only `ip_forward`.
- Xwayland shows vsynced programs at about 60 fps on any panel when it copies their picture: `TIMER_LEN_COPY` is 17 ms in `xwayland-present.c`. Zygone's own client reached 89.5 fps on the same 90 Hz panel.
- Holding a finger on XFCE's desktop opens no menu. Zygone sends touch and no mouse buttons.
