// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package zygone;

import android.os.IBinder;
import android.os.Parcel;

import java.lang.reflect.Method;

/**
 * Sets the panel's brightness without system_server, the way Android does it (BacklightAdapter in
 * LocalDisplayAdapter.java): through SurfaceFlinger where the composer supports it, else through
 * the vendor's lights HAL, which is AIDL on newer vendors and HIDL on older ones.
 */
final class Backlight {
    /** level is 0 to 255. Returns what was used, or null when nothing worked. */
    static String set(int level) {
        // Drivers may skip a write of the level they remember, and the panel may have lost it.
        String way = null;
        for (int step : level == 0 ? new int[] {0} : new int[] {0, level}) {
            way = works(() -> surfaceFlinger(step)) ? "SurfaceFlinger"
                    : works(() -> aidl(step)) ? "lights HAL (AIDL)"
                    : works(() -> hidl(step)) ? "lights HAL (HIDL)" : null;
        }
        return way;
    }

    /** One that fails is not the way here: the next is tried, and a phone with none keeps its guest. */
    private static boolean works(java.util.concurrent.Callable<Boolean> way) {
        try {
            return way.call();
        } catch (Exception e) {
            System.err.println("backlight: " + e);
            return false;
        }
    }

    /** Turns the panel itself on or off. */
    static void power(boolean on) throws ReflectiveOperationException {
        Class<?> control = Class.forName("android.view.SurfaceControl");
        control.getMethod("setDisplayPowerMode", IBinder.class, int.class)
                .invoke(null, builtInDisplay(control), on ? 2 : 0); // POWER_MODE_NORMAL, POWER_MODE_OFF
    }

    private static boolean surfaceFlinger(int level) {
        try {
            Class<?> control = Class.forName("android.view.SurfaceControl");
            IBinder display = builtInDisplay(control);
            return (Boolean) control.getMethod("getDisplayBrightnessSupport", IBinder.class).invoke(null, display)
                    && (Boolean) control.getMethod("setDisplayBrightness", IBinder.class, float.class)
                            .invoke(null, display, level / 255f);
        } catch (ReflectiveOperationException older) {
            return false; // before Android 10
        }
    }

    private static IBinder display;

    private static IBinder builtInDisplay(Class<?> control) throws ReflectiveOperationException {
        if (display == null)
            display = findDisplay(control); // a process can load the library behind it only once
        return display;
    }

    private static IBinder findDisplay(Class<?> control) throws ReflectiveOperationException {
        Class<?> owner = control;
        try {
            // Android 14 moved the display lookups to services.jar. Brightness stayed in SurfaceControl.
            owner = new dalvik.system.PathClassLoader("/system/framework/services.jar",
                    ClassLoader.getSystemClassLoader()).loadClass("com.android.server.display.DisplayControl");
            Method load = Runtime.class.getDeclaredMethod("loadLibrary0", Class.class, String.class);
            load.setAccessible(true);
            load.invoke(Runtime.getRuntime(), owner, "android_servers");
        } catch (ClassNotFoundException older) {
            // They are still in SurfaceControl.
        }
        long[] ids = (long[]) owner.getMethod("getPhysicalDisplayIds").invoke(null); // Android 10 and newer
        return (IBinder) owner.getMethod("getPhysicalDisplayToken", long.class).invoke(null, ids[0]);
    }

    private static int color(int level) {
        return 0xff000000 | level << 16 | level << 8 | level;
    }

    /** android.hardware.light.ILights */
    private static boolean aidl(int level) throws Exception {
        final String name = "android.hardware.light.ILights";
        IBinder lights = (IBinder) Class.forName("android.os.ServiceManager")
                .getMethod("getService", String.class).invoke(null, name + "/default");
        if (lights == null)
            return false;
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        data.writeInterfaceToken(name);
        lights.transact(2, data, reply, 0); // getLights()
        reply.readException();
        for (int n = reply.readInt(); n > 0; n--) {
            if (reply.readInt() == 0)
                continue;
            int start = reply.dataPosition(), size = reply.readInt();
            int id = reply.readInt();
            reply.readInt(); // ordinal
            boolean backlight = reply.readByte() == 0;
            reply.setDataPosition(start + size);
            if (!backlight)
                continue;
            Parcel set = Parcel.obtain(), done = Parcel.obtain();
            set.writeInterfaceToken(name);
            set.writeInt(id);
            set.writeInt(1); // the state is not null
            set.writeInt(6 * 4); // its size: this, color, flashMode, flashOnMs, flashOffMs, brightnessMode
            set.writeInt(color(level));
            for (int i = 0; i < 4; i++)
                set.writeInt(0);
            lights.transact(1, set, done, 0); // setLightState()
            done.readException();
            return true;
        }
        return false;
    }

    /** android.hardware.light@2.0::ILight. Not tested yet: no phone with it was at hand. */
    private static boolean hidl(int level) throws Exception {
        final String name = "android.hardware.light@2.0::ILight";
        Class<?> binder = Class.forName("android.os.IHwBinder"), parcel = Class.forName("android.os.HwParcel");
        Class<?> blob = Class.forName("android.os.HwBlob");
        Object light;
        try {
            light = Class.forName("android.os.HwBinder").getMethod("getService", String.class, String.class)
                    .invoke(null, name, "default");
        } catch (java.lang.reflect.InvocationTargetException missing) {
            return false;
        }
        Object state = blob.getConstructor(int.class).newInstance(5 * 4); // LightState
        Method putInt32 = blob.getMethod("putInt32", long.class, int.class);
        for (int i = 0; i < 5; i++)
            putInt32.invoke(state, i * 4L, i == 0 ? color(level) : 0);
        Object request = parcel.getConstructor().newInstance(), reply = parcel.getConstructor().newInstance();
        parcel.getMethod("writeInterfaceToken", String.class).invoke(request, name);
        parcel.getMethod("writeInt32", int.class).invoke(request, 0); // Type.BACKLIGHT
        parcel.getMethod("writeBuffer", blob).invoke(request, state);
        binder.getMethod("transact", int.class, parcel, parcel, int.class).invoke(light, 1, request, reply, 0); // setLight()
        parcel.getMethod("verifySuccess").invoke(reply);
        return (Integer) parcel.getMethod("readInt32").invoke(reply) == 0; // Status.SUCCESS
    }
}
