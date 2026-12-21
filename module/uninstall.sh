#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Ends the daemon if it runs, then removes all Zygone kept for itself: the
# program, its log, the guest folder, and the mouse, touchpad and menu settings.
[ -f /data/local/zygone/bin/zygone ] && /data/local/zygone/bin/zygone stop >/dev/null 2>&1
rm -rf /data/local/zygone
