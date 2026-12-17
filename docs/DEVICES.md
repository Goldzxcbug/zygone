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
| Clawd, `--takeover` | seen | seen | never: live router | |
| XFCE, stock Xwayland, Android's UI on | pixels, touch not tried | | | |
| XFCE, stock Xwayland, `--takeover`: touch, scrolling, two fingers, Volume Down | seen | | never: live router | |
| Sound during `--takeover`, from PulseAudio | heard (test tone), pipe played | | never: live router | |
| A container that boots after Android is gone: XFCE, NetworkManager joins Wi-Fi, Docker starts | pixels, used by hand | | never: live router | |
| OpenGL in that XFCE, through VirGL | pixels, `virgl (Mali-G57 MC2)` | | | |

## The guest's GPU is the guest's business

Zygone takes plain pixels and does not care who made them. On the A16, 17 December 2026, in an unprivileged
Debian 13 container with no GPU device inside, under XFCE and a stock Xwayland, `glmark2 -s 900x900`:

| Scene | VirGL, on the phone's Mali | llvmpipe, on the CPU |
|---|---|---|
| build | 86 fps | 94 fps |
| refract | 44 fps | 8 fps |
| terrain | 21 fps | 3 fps |

VirGL's server ran on the Android side and Droidspaces put its socket into the container. Nothing in Zygone was
different between the two.

## Before this repository

The prototype went further on the A16: XFCE with touch and Android's UI stopped, seen.
It also showed Clawd on the S10. See [research](research/README.md).

Not tested anywhere: Android 10 and 11, phones held sideways, the older HIDL lights service, and any phone
that is not a Samsung.
