#!/bin/sh
# The boot script, with a program that warns first and then says why it does not start. usage: test_module.sh DIR
set -e
mkdir -p "$1/zygone/bin" "$1/module"
cp module/module.prop "$1/module/"
sed "s|^ZG_DIR=.*|ZG_DIR=$1/zygone|" module/post-fs-data.sh >"$1/module/post-fs-data.sh"
cat >"$1/zygone/bin/zygone" <<'EOF'
#!/bin/sh
echo "warning: cgroup.procs: Permission denied" >&2
printf '\033[31m[-]\033[0m payload.jar: No space left on device\n' >&2
exit 1
EOF
chmod 755 "$1/zygone/bin/zygone"
sh "$1/module/post-fs-data.sh"
grep "^description=" "$1/module/module.prop"
grep -qx "description=🔴 Not started: payload.jar: No space left on device" "$1/module/module.prop"
