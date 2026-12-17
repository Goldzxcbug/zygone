# How Android reaches the panel

## The layers

| Layer | What it is | Who writes it |
|---|---|---|
| App, or our tool | Draws pictures into buffers | us |
| **SurfaceFlinger** | Android's compositor. Takes everyone's buffers and decides what goes on screen. | Google |
| **Composer HAL** | A vendor service that takes SurfaceFlinger's layers and shows them. HAL means hardware abstraction layer. | the phone's vendor |
| Kernel display driver | DRM (`/dev/dri/card0`) or framebuffer (`/dev/graphics/fb0`) | the phone's vendor |

The line between SurfaceFlinger and the composer HAL is the open standard. Google tests it, because
a GSI (Google's generic system image) has to run on every vendor's phone.

## The composer HAL by vendor age

AOSP lists what a vendor must ship in its compatibility matrices.

| Vendor level | Composer interface |
|---|---|
| Android 9 | HIDL `composer@2.1`. Android 9's SurfaceFlinger asks for it by name. |
| 6 (Android 12) | HIDL 2.1 to 2.4 |
| 7 (Android 13) | HIDL 2.1 to 2.4, or AIDL `composer3` v1 |
| 8 (Android 14) | AIDL `composer3` v2 |
| 202404 | AIDL `composer3` v3 |
| 202504 and 202604 | AIDL `composer3` v4 |

HIDL and AIDL are two generations of Android's interface language. A tool that talks to the composer
directly has to speak both. SurfaceFlinger already does.

## What the A16 shows

| Process | Display files it holds |
|---|---|
| `surfaceflinger` | none. Binder, hwbinder, memory heaps and `/dev/mtk_mdp`. |
| `composer@3.1-service` | `/dev/dri/card0`, twice, and `/dev/mtk_mdp` |

The phone has no `/dev/fb*` at all.

## Three ways in

| | Raw DRM or fbdev | Composer HAL directly | **SurfaceFlinger layer** |
|---|---|---|---|
| Example | recovery-console, AOSP recovery | Droidian, Sailfish, the Lenovo tablets | bootanimation, asoft, this test |
| Must stop | composer and SurfaceFlinger | SurfaceFlinger | nothing |
| We handle | every vendor's driver | HIDL and AIDL, buffers, vsync, fences | one layer |
| Breaks when | a vendor driver is odd | the HAL version changes | Android's hidden Java API changes |

Killing everything that holds `/dev/dri/*` and then drawing is the first column. Only one process
can be DRM master, so the composer has to go first. It works, and it makes the vendor driver our
problem.
