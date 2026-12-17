# Findings

Small problems seen and not fixed yet, one line each. Delete a line with the commit that fixes it.

- `take_over()` always sleeps 1 second for the panel to come back. Waiting for SurfaceFlinger itself would be shorter and surer.
- The watchdog feeding in `takeover.c` has never run: none of the phones here keeps one open.
- `wm size` and `dumpsys` take a moment, so a guest waits before its first picture. Not measured.
- Xwayland 24.1.6 says "missing viewport support in the compositor, ignoring fullscreen". It still fills the panel, because every window is told to.
- A Droidspaces container in NAT mode had no internet after Android's UI was stopped and started a few times on the A16. It worked before. Not looked into: Droidspaces may have to set its rules again, or `give_back()` may have to tell it.
