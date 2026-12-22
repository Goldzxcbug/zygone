// Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later
package com.zygone.app;

import android.app.PendingIntent;
import android.content.Intent;
import android.os.Build;
import android.service.quicksettings.TileService;

/** A button, not a switch: it opens Show, which closes the shade and asks for the unlock first. */
public final class Tile extends TileService {
    @Override
    public void onStartListening() {
        android.service.quicksettings.Tile tile = getQsTile();
        if (tile == null)
            return;
        tile.setState(android.service.quicksettings.Tile.STATE_INACTIVE);
        tile.setSubtitle(getString(R.string.tile_action));
        tile.updateTile();
    }

    @Override
    @SuppressWarnings("deprecation") // the Intent form is the only one before Android 14, and refused from it on
    public void onClick() {
        Intent show = new Intent(this, Show.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
            startActivityAndCollapse(PendingIntent.getActivity(this, 0, show, PendingIntent.FLAG_IMMUTABLE));
        else
            startActivityAndCollapse(show);
    }
}
