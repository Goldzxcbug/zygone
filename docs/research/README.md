# The research before Zygone

> [!NOTE]
> Notes from 17 December 2026, before this repository. The prototype they describe used Anland's protocol and
> lives in a fork of Anland. Paths under `research/` and `poc/` mean Ravindu's `hal-display-research` folder,
> which is not public: it holds raw logs, screenshots and saved pages.

Researched and tested on 17 December 2026. Test phones: Galaxy A16 5G (SM-A166P, MediaTek MT6835,
Android 15 system on an Android 13 vendor) and Galaxy S10 (Exynos 9820, framebuffer, no DRM).

> [!TIP]
> **Short version.** The idea works. Android has a standard display interface that every vendor
> implements, and a root process with no app can use it. On the A16 that gave 90 fps on a 90 Hz
> panel with no GPU composition. Anland already has the KWin side. The missing piece is a small
> presenter that replaces the Anland app. With Android's UI stopped the A16 panel stays
> dark until the tool sets the backlight again. With that fix it shows our layer
> at 90 fps with no Android UI.

## Facts to remember

| Question | Answer |
|---|---|
| What makes one GSI work on DRM and framebuffer phones? | The vendor's **composer HAL**. It owns the display device. |
| Who opens `/dev/dri/card0` on the A16? | `composer@3.1-service`. SurfaceFlinger does not open it. |
| Can a root process draw with no app? | Yes, on the A16 (DRM) and the S10 (framebuffer), with the same program. |
| Does it work with Android's UI stopped? | Yes on Galaxy S24/S25 Ultra (asoft project). Yes on the A16 too, once the backlight is set again. |
| Do custom recoveries work this way? | AOSP's does not. `minui` tries DRM, then fbdev, directly. |
| Has anyone built this exact tool? | Not found. The closest projects are in [prior-art.md](prior-art.md). |
| Is libhybris needed? | Not for the display, if the presenter runs on the Android side. |

## Pages

- [how-it-works.md](how-it-works.md): the Android display stack, and which part is the standard.
- [a16-tests.md](a16-tests.md): what was run on the A16, what was seen, and how the black screen was solved.
- [prior-art.md](prior-art.md): who does something close, and what to take from each.
- [guest-rotation.md](guest-rotation.md): what a nested KWin does when it turns or scales its own display.
- [menu.md](menu.md) and [osk.md](osk.md): the build specs of Zygone's menu and its keyboard.
- [scaling.md](scaling.md): why Zoom is blurred, what each desktop listens to, and what makes it sharp.
- [references.md](references.md): sources and the fact-check table.

Test code is in `poc/sf-layer/`. Raw logs and saved pages are in `research/`.
