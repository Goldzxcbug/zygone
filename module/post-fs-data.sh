#!/system/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Starts Zygone's daemon at boot, before zygote, and shows how it went in the
# module's description. Never setprop here: it deadlocks this stage.

MODDIR=${0%/*}
PROP=$MODDIR/module.prop
ZG_DIR=/data/local/zygone
ZYGONE=$ZG_DIR/bin/zygone
ERR=$ZG_DIR/boot.err

mkdir -p "$ZG_DIR"
exec >"$ZG_DIR/boot.log" 2>&1

log() {
  echo "[$(date '+%Y-%m-%d %H:%M:%S')] $*"
}

# Reasons hold / & and quotes, which break a sed s///. The line is written
# as is into a new file, and that file replaces module.prop.
describe() {
  log "description: $1"
  while IFS= read -r line || [ -n "$line" ]; do
    case $line in
      description=*) printf 'description=%s\n' "$1" ;;
      *) printf '%s\n' "$line" ;;
    esac
  done <"$PROP" >"$PROP.new" && mv -f "$PROP.new" "$PROP"
}

# Otherwise the manager shows the last boot's result if this one stops early.
describe "⏳ Starting the daemon"

if [ ! -f "$ZYGONE" ]; then
  describe "🔴 Not started: $ZYGONE is missing"
  exit 0
fi

# To files, never through $(...): the daemon outlives this script, and a pipe
# it kept open would hold the boot here.
log "running $ZYGONE daemon"
"$ZYGONE" daemon 2>"$ERR"
status=$?
cat "$ERR"
log "exit status $status"

if [ "$status" -ne 0 ]; then
  # Not a warning: those come first, and the reason after them.
  why=$(grep -m 1 -v '^warning' "$ERR")
  # zygone colours its "[-]" for a terminal: neither belongs in a description.
  esc=$(printf '\033')
  why=$(printf '%s' "$why" | sed "s/$esc\[[0-9;]*m//g; s/^\[-\] //")
  describe "🔴 Not started: ${why:-zygone daemon exited with $status}"
  exit 0
fi

# take_lock()'s file: the daemon's pid and a newline.
read -r pid <"$ZG_DIR/lock"
if [ -n "$pid" ]; then
  describe "🟢 Daemon running (PID $pid)"
else
  log "$ZG_DIR/lock holds no pid"
  describe "🟢 Daemon running"
fi
