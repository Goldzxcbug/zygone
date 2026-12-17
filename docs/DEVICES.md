# Devices

Filled in from real runs only. "Seen" means on the panel by a person, "pixels" means a checked screenshot.

| | Galaxy A16 5G | Galaxy A01 | Galaxy S10 | Galaxy M14 |
|---|---|---|---|---|
| Model | SM-A166P | SM-A015G | Exynos 9820, custom ROM | not connected yet |
| Android, its vendor part | 15, 13 | 12, 12 | 15, 12 | |
| Android is | 64-bit | **32-bit** | 64-bit | |
| Kernel display driver | DRM | framebuffer | framebuffer | |
| Composer service | AIDL composer3 | HIDL 2.1 | HIDL 2.2 | |
| Android draws at | 1080x2340, 90 Hz | 720x1520, 60 Hz | 1080x2280 on a 1440x3040 panel, 60 Hz | |
| `zygone check` | ok | ok | | |
| Clawd, Android's UI on | pixels, 89.5 fps | pixels, 59.9 fps | | |
| Clawd, from a container | ran, 89.5 fps | ran, 59.9 fps | | |
| Clawd, `--takeover` | | | never: live router | |
| XFCE, stock Xwayland, Android's UI on | pixels, touch not tried | | | |

The prototype before this repository went further on the A16: XFCE with touch and Android's UI stopped, seen.
It also showed Clawd on the S10. See [research](research/README.md).

Not tested anywhere: Android 10 and 11, phones held sideways, the older HIDL lights service, and any phone
that is not a Samsung.
