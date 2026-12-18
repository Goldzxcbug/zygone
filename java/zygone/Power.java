// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package zygone;

import android.os.IBinder;
import android.os.Parcel;

/**
 * Tells the power HAL that a finger is on the panel, as Android does for its own touches
 * (InputDispatcher pokes PowerManagerService, which calls setBoost(INTERACTION)). Zygone holds the
 * touchscreen, so Android sends none. Many vendors raise the CPU's and the GPU's clocks for it.
 */
final class Power {
    private static final String NAME = "android.hardware.power.IPower";
    private static final int SET_BOOST = 3, IS_BOOST_SUPPORTED = 4; // the order in IPower.aidl
    private static final int INTERACTION = 0;
    private static IBinder hal;
    private static boolean asked;

    static void interaction() {
        try {
            if (!asked) {
                asked = true;
                hal = supported();
                System.err.println(hal == null ? "no touch boost: the power HAL has none" : "touch boost");
            }
            if (hal == null)
                return;
            Parcel data = Parcel.obtain();
            data.writeInterfaceToken(NAME);
            data.writeInt(INTERACTION);
            data.writeInt(0); // its duration: the vendor's own
            hal.transact(SET_BOOST, data, null, IBinder.FLAG_ONEWAY);
            data.recycle();
        } catch (Exception e) {
            hal = null; // and the visit goes on without it
            System.err.println("no touch boost: " + e);
        }
    }

    private static IBinder supported() throws Exception {
        IBinder power = (IBinder) Class.forName("android.os.ServiceManager")
                .getMethod("getService", String.class).invoke(null, NAME + "/default");
        if (power == null)
            return null;
        Parcel data = Parcel.obtain(), reply = Parcel.obtain();
        data.writeInterfaceToken(NAME);
        data.writeInt(INTERACTION);
        power.transact(IS_BOOST_SUPPORTED, data, reply, 0);
        reply.readException();
        boolean yes = reply.readInt() != 0;
        data.recycle();
        reply.recycle();
        return yes ? power : null;
    }
}
