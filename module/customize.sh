#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Magisk and KernelSU: keep the zygone this kernel runs. Neither Android's
# $ARCH nor uname -m tells the kernel: the Galaxy A01's 32-bit Android says
# arm and armv8l on a 64-bit kernel, which needs the 64-bit program. That one
# runs only on a 64-bit kernel, so it is tried.

SKIPUNZIP=0
ZYGONE=/data/local/zygone/bin/zygone

chmod 0755 "$MODPATH/bin/zygone" "$MODPATH/bin/zygone-armhf"
if "$MODPATH/bin/zygone" help >/dev/null 2>&1; then
  BIN=zygone
elif "$MODPATH/bin/zygone-armhf" help >/dev/null 2>&1; then
  BIN=zygone-armhf
else
  abort "! Neither of Zygone's programs runs on this $(uname -m) kernel"
fi

# A rename, not a copy over it: a running daemon keeps its old file, and
# writing into a running program fails with "Text file busy".
mkdir -p "${ZYGONE%/*}" || abort "! Cannot make ${ZYGONE%/*}"
mv -f "$MODPATH/bin/$BIN" "$ZYGONE" || abort "! Cannot install $ZYGONE"
rm -rf "$MODPATH/bin"
set_perm "$ZYGONE" 0 0 0755

[ "$BIN" = zygone ] && KIND=64-bit || KIND=32-bit
ui_print "- Zygone for a $KIND kernel installed to $ZYGONE"
ui_print "- Its daemon starts at the next boot."
if "$ZYGONE" status >/dev/null 2>&1; then
  ui_print "- An older Zygone is still running. Reboot, or run"
  ui_print "  '$ZYGONE stop' and then '$ZYGONE daemon' as root."
fi
