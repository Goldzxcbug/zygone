// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package com.zygone.app;

import android.app.Activity;
import android.app.KeyguardManager;
import android.os.Bundle;
import android.os.Handler;
import android.util.Log;
import android.widget.Toast;
import java.io.IOException;
import java.util.concurrent.TimeUnit;

/**
 * The whole app: runs `zygone show` as root, and says why when no desktop came. It draws nothing. It is
 * an activity because Android shows the toasts and the root manager's question of one that is in front.
 */
public final class Show extends Activity {
    private static final String ZYGONE = "/data/local/zygone/bin/zygone";
    // Not what su itself exits with when the answer is no.
    private static final int NO_MODULE = 10, NO_DAEMON = 11, NO_DESKTOP = 12;
    private static final String SCRIPT = "[ -f " + ZYGONE + " ] || exit " + NO_MODULE + "; "
            + ZYGONE + " status || exit " + NO_DAEMON + "; "
            + ZYGONE + " show || exit " + NO_DESKTOP;
    // Longer than a root manager waits for its user, 60 at most in Magisk, and than `zygone show` for the daemon.
    private static final int SECONDS = 70;
    private static final int TOAST_MS = 3500; // Toast.LENGTH_LONG

    private static int starts; // main thread only

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        // The tile makes Android ask for the PIN, and One UI starts us behind that question all the same.
        KeyguardManager lock = getSystemService(KeyguardManager.class);
        if (!lock.isKeyguardLocked()) {
            start();
            return;
        }
        lock.requestDismissKeyguard(this, new KeyguardManager.KeyguardDismissCallback() {
            @Override
            public void onDismissSucceeded() {
                start();
            }

            @Override
            public void onDismissCancelled() {
                finish();
            }

            @Override
            public void onDismissError() {
                Log.w("zygone", "locked, and Android would not ask for the unlock");
                finish();
            }
        });
    }

    private void start() {
        int mine = ++starts;
        new Thread(() -> {
            int why = show();
            runOnUiThread(() -> {
                if (why != 0)
                    Toast.makeText(this, why, Toast.LENGTH_LONG).show();
                finish();
                // KernelSU decides when a process starts: this one would never see that it was allowed since.
                // Not before the toast is over, which Android 10 draws from here, nor under a newer tap's question.
                if (why == R.string.no_root)
                    new Handler(getMainLooper()).postDelayed(() -> {
                        if (starts == mine)
                            System.exit(0);
                    }, TOAST_MS);
            });
        }).start();
    }

    /** What to tell the user, or 0. */
    private static int show() {
        Process su = null;
        try {
            su = new ProcessBuilder("su", "-c", SCRIPT).redirectErrorStream(true).start();
            su.getOutputStream().close();
            if (!su.waitFor(SECONDS, TimeUnit.SECONDS)) {
                Log.e("zygone", "su did not end in " + SECONDS + " seconds");
                return R.string.no_root;
            }
            int status = su.exitValue();
            if (status != 0)
                Log.w("zygone", "su ended with " + status);
            switch (status) {
                case 0:
                    return 0;
                case NO_MODULE:
                    return R.string.no_module;
                case NO_DAEMON:
                    return R.string.no_daemon;
                case NO_DESKTOP:
                    return R.string.no_desktop;
                default:
                    return R.string.no_root;
            }
        } catch (IOException e) {
            Log.w("zygone", "no su", e); // KernelSU hides it from an app that is not allowed
            return R.string.no_root;
        } catch (InterruptedException e) {
            return 0; // nobody interrupts this thread
        } finally {
            if (su != null)
                su.destroy();
        }
    }
}
