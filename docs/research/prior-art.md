# Who does something close

## Same method: a SurfaceFlinger layer with no app

| Project | State | Take from it |
|---|---|---|
| [asoft](https://github.com/alpersamur3/asoft-ios-android) and its [display helper](https://github.com/alpersamur3/asoft-hosted) | 1,176 stars, MIT, active December 2026 | **The best reference.** Stops zygote and `system_server`, keeps SurfaceFlinger, draws from `app_process`. Samsung S24 and S25 Ultra. |
| [ANativeComp-Wayland](https://github.com/Minecraftcon/ANativeComp-Wayland) | 0 stars, October 2026 | The closest idea: one layer per Wayland window. Copies on the CPU. `importDmaBuf` is a stub. One Android 12 phone. |
| [androidNativeSurfaceImgui](https://github.com/muchenspace/androidNativeSurfaceImgui) | new, September 2026 | Same Java calls as our test. Claims Android 10+. |
| [AndroidSurfaceImgui](https://github.com/Bzi-Han/AndroidSurfaceImgui) | claims Android 5 to 16 | Pure C++. Shows why not to: it needs a symbol table per Android version. |
| [foxy-boot](https://github.com/kitsunyan/foxy-boot) | dead | A boot animation replacement. Broke on Android 10 when `getBuiltInDisplay` went away. |

asoft shows iOS frames, not a Linux desktop, but the display part is the same problem. What it does
that our test does not:

- stops the boot animation, and keeps stopping zygote, because init brings both back;
- feeds the software watchdog every 2 seconds;
- sets the display mode and projection itself;
- on Android 16+, hands four dma-bufs to the producer and shows them with no copy.

## KWin into Android buffers

[Anland](https://github.com/SuperTurtleDev/anland) already has KWin render into buffers the Android
side owns. Its presenter is an Android app. Open reports to plan for:

- #126: a Xiaomi tablet reports `stride = 0`, so the compositor cannot import the buffer.
- #77: `EGL_BAD_ALLOC` on a Galaxy Tab S7 after a resize.

Your fork already finds the dma-buf on MediaTek by size instead of taking the first descriptor.

## Composer HAL directly, SurfaceFlinger stopped

| Project | State | Note |
|---|---|---|
| [Lenovo M7](https://github.com/brtwrs/lenovo-m7-linux), [M8](https://github.com/brtwrs/lenovo-m8-linux), [M11](https://github.com/brtwrs/lenovo-m11-linux) | November 2026 | Debian chroot beside **stock** Android 9, 12 and 13 on MediaTek. The M11 runs Sway at 90 Hz. Good pitfall notes. |
| [Aurora](https://github.com/alghiffaryfa19/determination) | one phone, custom ROM | Container next to Android. HIDL works, AIDL listed as unsupported. |
| [OneOS](https://github.com/fahadalijaved/OneOS) | 1,003 stars, active | A second Android on the vendor composer. Found that the composer must be restarted after SurfaceFlinger is killed. |
| [Droidian wlroots](https://github.com/droidian/wlroots) | last commit May 2026 | The wlroots backend most others reuse. |
| [Sailfish plugin](https://github.com/mer-hybris/qt5-qpa-hwcomposer-plugin) | active | Qt on hwcomposer since the first HWC versions. |

All of these go through libhybris, which loads Android libraries into normal Linux programs.

- libhybris gained AIDL `composer3` support on 19 January 2026 (PR #578).
- No report was found of it driving a real device through wlroots.
- No project was found that talks to the composer over binder without libhybris.

## KWin's own hwcomposer backend

KDE removed it. The commit "Drop hwcomposer backend" is dated 15 December 2020. The reasons given:
Plasma Mobile dropped Halium phones, the team no longer had the test phone, and nobody could check
that the backend still worked.
