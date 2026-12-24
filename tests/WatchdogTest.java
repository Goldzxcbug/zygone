// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
import java.io.File;
import java.io.FileOutputStream;
import java.io.ObjectOutputStream;
import java.nio.file.Files;
import java.util.HashMap;

/**
 * zygone.Watchdog against files written as Android's PackageWatchdog writes them: a serialized
 * HashMap of each observer's boot mitigations since Android 15, a number as text before. usage:
 * WatchdogTest DIR
 */
public final class WatchdogTest {
    private static final long HOUR = 3600_000;
    private static int failed;

    private static File map(File dir, String name, int rescue, int rollback) throws Exception {
        HashMap<String, Integer> counts = new HashMap<>(); // the observers PackageWatchdog names
        counts.put("rescue-party-observer", rescue);
        counts.put("rollback-observer", rollback);
        File file = new File(dir, name);
        try (ObjectOutputStream out = new ObjectOutputStream(new FileOutputStream(file))) {
            out.writeObject(counts);
        }
        return file;
    }

    private static File text(File dir, String name, String content) throws Exception {
        File file = new File(dir, name);
        Files.write(file.toPath(), content.getBytes("UTF-8"));
        return file;
    }

    private static void expect(String what, int got, int wanted) {
        if (got != wanted) {
            System.err.println(what + ": got " + got + ", wanted " + wanted);
            failed = 1;
        }
    }

    public static void main(String[] args) throws Exception {
        File dir = new File(args[0]);
        long now = 5 * HOUR;
        expect("no file: nothing acted", zygone.Watchdog.verdict(new File(dir, "none"), now, 0), 0);
        expect("all at 0", zygone.Watchdog.verdict(map(dir, "zero", 0, 0), now, now - 60_000), 0);
        File acted = map(dir, "acted", 1, 0);
        expect("one mitigation, a minute ago", zygone.Watchdog.verdict(acted, now, now - 60_000), 1);
        expect("one mitigation, after a reboot", zygone.Watchdog.verdict(acted, 30_000, 0), 1);
        expect("one mitigation, more than an hour ago: Android resets it first",
                zygone.Watchdog.verdict(acted, now, now - HOUR - 1), 0);
        expect("the older number, 2", zygone.Watchdog.verdict(text(dir, "two", "2"), now, now - 1), 1);
        expect("the older number, 0", zygone.Watchdog.verdict(text(dir, "nought", "0"), now, now - 1), 0);
        expect("anything else fails closed",
                zygone.Watchdog.verdict(text(dir, "junk", "\u00ac\u00ed junk"), now, now - 1), 2);
        // A folder nobody can look into, for root too: a link to itself.
        File loop = new File(dir, "loop");
        Files.deleteIfExists(loop.toPath());
        Files.createSymbolicLink(loop.toPath(), loop.toPath());
        expect("a file we may not look at fails closed", zygone.Watchdog.verdict(new File(loop, "count"), now, now - 1),
                2);
        System.exit(failed);
    }
}
