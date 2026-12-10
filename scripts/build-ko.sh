#!/bin/bash
# W2: module-only build of rtl8xxxu (+SDIO glue) against the rouge 7.2 worktree.
# Pattern reused from gxl-ge2d/scripts/build-ko.sh (KBUILD_MODPOST_WARN,
# LOCALVERSION must match the board kernel, BTF section stripped).
# usage: build-ko.sh [out-ko-path]
set -e
WT=/home/qvy/Downloads/aml-x96q-rouge-905l/cache/sources/linux-kernel-worktree/7.2__meson64__arm64
SRC="$(cd "$(dirname "$0")/../src/rtl8xxxu" && pwd)"
OUT=${1:-/tmp/rtl8xxxu.ko}

rsync -a --delete \
  --exclude '*.o' --exclude '*.ko' --exclude '*.mod' --exclude '*.mod.c' \
  --exclude '.*.cmd' --exclude 'modules.order' --exclude '.*.built.ko' \
  "$SRC/" "$WT/drivers/net/wireless/realtek/rtl8xxxu/"

podman run --rm --security-opt label=disable -v "$WT":/k:z debian:trixie bash -c '
  set -e -o pipefail
  apt-get -qq update >/dev/null
  apt-get -qq -y install build-essential gcc-aarch64-linux-gnu \
      binutils-aarch64-linux-gnu flex bison libelf-dev dwarves >/dev/null 2>&1
  cd /k
  ./scripts/config --enable RTL8XXXU_SDIO
  # CROSS_COMPILE is MANDATORY here: olddefconfig re-evaluates cc-option
  # Kconfig tests with $(CC); without the cross gcc it tests host x86 gcc and
  # silently drops compiler-dependent symbols (e.g. STACKPROTECTOR_PER_TASK,
  # which corrupts guard flags for every later module build in this tree).
  make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig >/dev/null
  make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- syncconfig
  make -j32 ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- \
      LOCALVERSION=-edge-meson64 KBUILD_MODPOST_WARN=1 \
      M=drivers/net/wireless/realtek/rtl8xxxu modules 2>&1 | tail -15
  aarch64-linux-gnu-objcopy --remove-section=.BTF \
      drivers/net/wireless/realtek/rtl8xxxu/rtl8xxxu.ko
  cp drivers/net/wireless/realtek/rtl8xxxu/rtl8xxxu.ko /k/.rtl8xxxu-built.ko
'

cp "$WT/.rtl8xxxu-built.ko" "$OUT"
rm -f "$WT/.rtl8xxxu-built.ko"
modinfo "$OUT" | grep -E '^(vermagic|name|firmware:.*8188e)' || true
md5sum "$OUT"
echo BUILD-OK
