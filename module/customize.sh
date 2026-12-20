#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Magisk and KernelSU: keep the zygone this kernel runs. Neither Android's
# $ARCH nor uname -m tells the kernel: the Galaxy A01's 32-bit Android says
# arm and armv8l on a 64-bit kernel, which needs the 64-bit program. That one
# runs only on a 64-bit kernel, so it is tried.

SKIPUNZIP=0

chmod 0755 "$MODPATH/bin/zygone" "$MODPATH/bin/zygone-armhf"
if "$MODPATH/bin/zygone" help >/dev/null 2>&1; then
  BIN=zygone
elif "$MODPATH/bin/zygone-armhf" help >/dev/null 2>&1; then
  BIN=zygone-armhf
else
  abort "! Neither of Zygone's programs runs on this $(uname -m) kernel"
fi

mkdir -p "$MODPATH/system/bin"
mv "$MODPATH/bin/$BIN" "$MODPATH/system/bin/zygone"
rm -rf "$MODPATH/bin"
set_perm "$MODPATH/system/bin/zygone" 0 0 0755

[ "$BIN" = zygone ] && KIND=64-bit || KIND=32-bit
ui_print "- Zygone for a $KIND kernel installed"
ui_print "- After a reboot, run 'zygone check' from a root shell."
ui_print "- KernelSU needs a metamodule that mounts /system for it to be found."
