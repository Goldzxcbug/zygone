// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package zygone;

import android.content.Context;
import android.graphics.PixelFormat;
import android.os.Looper;
import android.os.PowerManager;
import android.view.Surface;
import android.view.SurfaceControl;

/**
 * A fullscreen SurfaceFlinger layer with no app behind it, for the Wayland server in libzygone.so.
 * zygone starts this with app_process. It needs no Activity and no system_server, and SurfaceFlinger
 * drops the layer when the process ends.
 *
 * usage: Screen LIB LISTEN_FD CONTROL_FD WIDTH HEIGHT HZ WIDTH_MM HEIGHT_MM EMPTY_MS TOP SPEAKER_FD
 */
public final class Screen {
    private static SurfaceControl layer;
    private static PowerManager.WakeLock awake;

    public static void main(String[] args) throws Exception {
        int[] n = new int[args.length];
        for (int i = 1; i < args.length; i++)
            n[i] = Integer.parseInt(args[i]);
        System.load(args[0]);
        // No buffer yet and not visible: Android stays on the panel until show().
        layer = new SurfaceControl.Builder().setName("zygone").setBufferSize(n[3], n[4])
                .setFormat(PixelFormat.RGBA_8888).setOpaque(true).build();
        boolean served = serve(new Surface(layer), n[1], n[2], n[3], n[4], n[5], n[6], n[7], n[8], n[9], n[10],
                n[11], n[12], n[13]);
        System.exit(served ? 0 : 1);
    }

    private static native boolean serve(Surface surface, int listenFd, int controlFd, int width, int height,
                                        int hz, int widthMm, int heightMm, int emptyMs, int top, int speakerFd,
                                        int turn, int zoom, int settingsFd);

    /**
     * Called by serve() when the panel is ours. backlight is 0 to 255, or -1 when Android's UI still
     * runs and takes care of it.
     */
    private static void show(int backlight) throws Exception {
        SurfaceControl.Transaction t = new SurfaceControl.Transaction();
        // Hidden API: a layer with no parent has to be put on a display's layer stack. 0 is the built-in one.
        SurfaceControl.Transaction.class.getMethod("setLayerStack", SurfaceControl.class, int.class)
                .invoke(t, layer, 0);
        t.setLayer(layer, Integer.MAX_VALUE - 1).setVisibility(layer, true).apply();
        if (backlight < 0) {
            stayAwake();
            return;
        }
        String way = Backlight.set(backlight);
        System.err.println(way == null ? "no way to set the backlight" : "backlight " + backlight + ", " + way);
    }

    /** Called by serve() when Android's UI shows again over a guest that stays: only with Android's UI up. */
    private static void hide() {
        new SurfaceControl.Transaction().setVisibility(layer, false).apply();
        if (awake != null && awake.isHeld())
            awake.release(); // Android turns the panel off again as it likes
    }

    /** Called by serve() for the power key, while Android's UI is gone. -1 is off, else the backlight. */
    private static void power(int backlight) throws Exception {
        if (backlight < 0)
            Backlight.set(0);
        Backlight.power(backlight >= 0);
        if (backlight >= 0)
            Backlight.set(backlight); // the panel loses it when it goes off
    }

    private static final int STREAM_MUSIC = 3;
    private static final int SPEAKER = 0x2; // AudioSystem.DEVICE_OUT_SPEAKER
    private static int pinnedFrom = -1;     // the speaker's step before pin(1)

    /**
     * Called by serve() while the guest's desktop has the volume keys: Android's media volume on the speaker is
     * held at its top step, so the desktop's own volume is the only one, and its 100% is the phone's. 0 puts back
     * what was there. Through AudioSystem, which works without system_server and saves nothing: AudioService
     * puts its own level back at the next change if this process dies. Headphones are left alone, as Android's
     * hearing limit is in AudioService.
     */
    private static void pin(int on) {
        try {
            Class<?> audio = Class.forName("android.media.AudioSystem");
            java.lang.reflect.Method get = audio.getMethod("getStreamVolumeIndex", int.class, int.class);
            java.lang.reflect.Method set = audio.getMethod("setStreamVolumeIndexAS", int.class, int.class, int.class);
            if (on != 0 && pinnedFrom < 0) {
                pinnedFrom = (Integer) get.invoke(null, STREAM_MUSIC, SPEAKER);
                int step = pinnedFrom;
                while (step < 100 && (Integer) set.invoke(null, STREAM_MUSIC, step + 1, SPEAKER) == 0)
                    step++; // audioserver refuses a step past the top
                System.err.println("media volume on the speaker: " + pinnedFrom + " held at " + step);
            } else if (on == 0 && pinnedFrom >= 0) {
                set.invoke(null, STREAM_MUSIC, pinnedFrom, SPEAKER);
                System.err.println("media volume on the speaker: back to " + pinnedFrom);
                pinnedFrom = -1;
            }
        } catch (ReflectiveOperationException e) {
            System.err.println("Android's media volume is left as it is: " + e); // two volumes then, as before
        }
    }

    /** Called by serve() at most every 100 ms while a finger is on the guest. */
    private static void touched() {
        Power.interaction();
    }

    /** Android gets no touches while the guest is shown, and would turn the panel off. */
    @SuppressWarnings("deprecation") // the replacement is a window flag, and there is no window
    private static void stayAwake() {
        if (awake != null) { // shown again after hide()
            awake.acquire();
            return;
        }
        try {
            Looper.prepareMainLooper();
            Class<?> thread = Class.forName("android.app.ActivityThread");
            Object main = thread.getMethod("systemMain").invoke(null);
            Context context = (Context) thread.getMethod("getSystemContext").invoke(main);
            awake = ((PowerManager) context.getSystemService(Context.POWER_SERVICE)).newWakeLock(
                    PowerManager.SCREEN_BRIGHT_WAKE_LOCK | PowerManager.ACQUIRE_CAUSES_WAKEUP, "zygone:screen");
            awake.acquire(); // until this process ends, or hide()
        } catch (ReflectiveOperationException | RuntimeException e) {
            System.err.println("the panel may turn itself off: " + e);
        }
    }
}
