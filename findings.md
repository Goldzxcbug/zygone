# Findings

Small problems seen and not fixed yet, one line each. Delete a line with the commit that fixes it.

- `take_over()` always sleeps 1 second for the panel to come back. Waiting for SurfaceFlinger itself would be shorter and surer.
- The watchdog feeding in `takeover.c` has never run: none of the phones here keeps one open.
- `wm size` and `dumpsys` take a moment, so a guest waits before its first picture. Not measured.
