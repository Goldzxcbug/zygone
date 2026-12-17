// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package zygone;

import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.RemoteException;

/**
 * The service "permission", which is gone with system_server. Native services wait for it without an
 * end: audioserver before every sound, until its own watchdog aborts it. After a few of those, Android
 * rolls back its system updates on the way back and reboots the phone.
 *
 * It says that only root and the system may do something, and that nobody belongs to an app. With no
 * app, audioserver does not go on to ask "appops", which is gone too. Android adds its own again when
 * it starts. By then this process has ended.
 */
final class Permission extends Binder {
    private static final int CHECK_PERMISSION = 1, NOTE_OP = 2, GET_PACKAGES_FOR_UID = 3, IS_RUNTIME_PERMISSION = 4,
            GET_PACKAGE_UID = 5;
    private static final int ROOT_UID = 0, SYSTEM_UID = 1000, MODE_ERRORED = 2;

    static void standIn() throws ReflectiveOperationException {
        Class.forName("android.os.ServiceManager").getMethod("addService", String.class, IBinder.class)
                .invoke(null, "permission", new Permission());
    }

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
