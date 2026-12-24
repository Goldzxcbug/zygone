// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package zygone;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.ObjectInputStream;
import java.nio.file.Files;
import java.util.Map;

/**
 * Whether Android's crash recovery acted on this phone so lately that a takeover is unsafe. Its
 * PackageWatchdog takes a mitigation (a reboot, and later a factory reset) after five starts of
 * system_server in ten minutes, and once it has, after only two, until an hour of uptime has passed
 * since then. Since Android 15 it keeps each observer's count in a file, serialized, and no longer in
 * the property zygone reads too (CrashRecovery's PackageWatchdog.java, android-15.0.0_r1 to 17.0.0_r2).
 *
 * usage: Watchdog FILE NOW_MS START_MS, uptime now and crashrecovery.boot_mitigation_start, both in ms.
 * Exits 10 when a takeover is safe, 11 when it is not, 12 when the file cannot be understood. Never 0:
 * app_process ends with that when Java did not start, or found no such class (AndroidRuntime.cpp).
 */
public final class Watchdog {
    private static final long WINDOW_MS = 3600_000; // DEFAULT_DEESCALATION_WINDOW_MS

    public static void main(String[] args) {
        int verdict = verdict(new File(args[0]), Long.parseLong(args[1]), Long.parseLong(args[2]));
        if (verdict == 2)
            System.err.println("cannot read " + args[0]);
        System.exit(10 + verdict);
    }

    public static int verdict(File file, long now, long start) {
        // Past the window, the next start of system_server resets every count before it looks at
        // them. The property is not kept over a reboot, which makes start 0 then.
        // Not !exists(), which is also the answer when we may not look.
        if (now - start > WINDOW_MS || Files.notExists(file.toPath()))
            return 0;
        try {
            byte[] bytes = Files.readAllBytes(file.toPath());
            // Before the observers kept their own counts, the file held one number as text.
            if (bytes.length < 2 || bytes[0] != (byte) 0xac || bytes[1] != (byte) 0xed)
                return Integer.parseInt(new String(bytes, "UTF-8").trim()) > 0 ? 1 : 0;
            try (ObjectInputStream in = new ObjectInputStream(new ByteArrayInputStream(bytes))) {
                for (Object count : ((Map<?, ?>) in.readObject()).values())
                    if (!(count instanceof Integer))
                        return 2;
                    else if ((Integer) count > 0)
                        return 1;
                return 0;
            }
        } catch (Exception other) {
            return 2;
        }
    }
}
