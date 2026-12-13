#!/bin/bash
# Build the drug-aware infusion pump binaries and a bootable QNX 8.0 QEMU image (aarch64le) that starts them at boot.
# Run on a QNX SDP 8.0 host (Linux x86_64) after `source ~/qnx800/qnxsdp-env.sh`.
#   scripts/mkimage.sh [image-dir]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMG="${1:-$ROOT/image}"
ARCH=aarch64le

command -v qcc >/dev/null || { echo "qcc not found: source qnxsdp-env.sh first" >&2; exit 1; }
make -C "$ROOT" ARCH=$ARCH
[ -f "$ROOT/ui/dist/index.html" ] || { echo "ui/dist missing: run 'npm run build' in ui/ first" >&2; exit 1; }

mkdir -p "$IMG"
cd "$IMG"
mkqnximage --type=qemu --arch=$ARCH --noprompt --hostname=icu-pump --ssh-ident=${SSH_IDENT:-none} --force 2>&1 | tail -3 || true

S=local/snippets
{
  echo "[uid=0 gid=0 type=dir dperms=755] infusion"
  echo "[uid=0 gid=0 type=dir dperms=755] infusion/bin"
  echo "[uid=0 gid=0 type=dir dperms=755] infusion/ui"
  for b in inf-plant inf-ctl inf-safety inf-gateway inf-chaos; do
    echo "[uid=0 gid=0 perms=755] infusion/bin/$b = $ROOT/build/$ARCH/$b"
  done
  echo "[uid=0 gid=0 perms=755] infusion/bin/slm = $QNX_TARGET/$ARCH/usr/sbin/slm"
  echo "[uid=0 gid=0 perms=644] infusion/slm.xml = $ROOT/scripts/target/slm.xml"
  (cd "$ROOT/ui/dist" && find . -type d ! -name . | sed 's|^\./||') | while read -r d; do
    echo "[uid=0 gid=0 type=dir dperms=755] infusion/ui/$d"
  done
  (cd "$ROOT/ui/dist" && find . -type f | sed 's|^\./||') | while read -r f; do
    echo "[uid=0 gid=0 perms=644] infusion/ui/$f = $ROOT/ui/dist/$f"
  done
} > $S/data_files.custom

cat > $S/post_start.custom <<'EOS'
echo "---> Starting drug-aware infusion pump under slm"
# slm runs above the CPU hogs (30) and the controller (50) so it can always restart the supervisor
on -p 57r /data/infusion/bin/slm -p 57 -r restart -R 60/min -b 0 -V /data/infusion/slm.xml &
if waitfor /dev/name/local/infusion/safety 10; then
  echo slm > /tmp/infusion-launcher
else
  echo "---> slm did not start the supervisor, starting it directly"
  echo direct > /tmp/infusion-launcher
  on -d /data/infusion/bin/inf-safety /data/infusion/bin /data/infusion/ui
fi
EOS

mkqnximage --build 2>&1 | tail -4
ls -la output/disk-qemu output/ifs.bin
