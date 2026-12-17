// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package zygone;

import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;
import java.io.IOException;

/**
 * Services of system_server that native services wait for while it is gone. A process of its own, with
 * the life of a takeover: zygone starts it before Android's UI stops, writes a byte into its standard
 * input once that is gone, and it ends when the other end of that pipe closes. Android adds its own
 * services again when it starts.
 */
public final class StandIn {
    public static void main(String[] args) throws IOException, ReflectiveOperationException {
        if (System.in.read() < 0)
            return;
        add("permission", new Permission());
        // Samsung's SurfaceFlinger asks it for more speed while it draws, and waits 5 seconds each time
        // that nobody is there: 3 frames in 14 seconds on a Galaxy S10. It only has to be there.
        add("CustomFrequencyManagerService", new Binder());
        while (System.in.read() >= 0) {
        }
    }

    private static void add(String name, IBinder service) throws ReflectiveOperationException {
        Class.forName("android.os.ServiceManager").getMethod("addService", String.class, IBinder.class)
                .invoke(null, name, service);
    }

    /**
     * audioserver asks it before every sound, and its own watchdog aborts it when no answer comes.
     * After a few of those, Android rolls back its system updates on the way back and reboots the phone.
     *
     * It says that only root and the system may do something, and that nobody belongs to an app. With no
     * app, audioserver does not go on to ask "appops", which is gone too.
     */
    private static final class Permission extends Binder {
        private static final int CHECK_PERMISSION = 1, NOTE_OP = 2, GET_PACKAGES_FOR_UID = 3,
                IS_RUNTIME_PERMISSION = 4, GET_PACKAGE_UID = 5;
        private static final int ROOT_UID = 0, SYSTEM_UID = 1000, MODE_ERRORED = 2;

        @Override
        protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
            if (code < CHECK_PERMISSION || code > GET_PACKAGE_UID)
                return super.onTransact(code, data, reply, flags);
            data.enforceInterface("android.os.IPermissionController");
            int answer = 0; // no packages, and not a runtime permission
            if (code == CHECK_PERMISSION) {
                data.readString(); // which one
                data.readInt(); // of which process
                int uid = data.readInt();
                answer = uid == ROOT_UID || uid == SYSTEM_UID ? 1 : 0;
            } else if (code == NOTE_OP) {
                answer = MODE_ERRORED;
            } else if (code == GET_PACKAGE_UID) {
                answer = -1;
            }
            reply.writeNoException();
            reply.writeInt(answer);
            return true;
        }
    }
}
