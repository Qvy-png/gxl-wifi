#!/bin/sh
# W3 spike: runtime swap vendor 8189es -> rtl8xxxu-sdio on the bench board.
# Run ON THE BOARD as root over the wired link. Auto-restores vendor ko on any failure.
set -x
KO=/tmp/rtl8xxxu-sdio.ko
FW=/tmp/rtl8188esfw.bin

restore_vendor() {
    echo "=== AUTO-RESTORE: reloading vendor 8189es ==="
    rmmod rtl8xxxu 2>/dev/null
    modprobe 8189es && echo "VENDOR_RESTORED" || echo "VENDOR_RESTORE_FAILED"
    exit 1
}

[ -f "$KO" ] || { echo "KO_MISSING"; exit 1; }
install -m 644 "$FW" /lib/firmware/rtlwifi/rtl8188esfw.bin || exit 1

dmesg -C
# rtl8xxxu needs mac80211 (vendor ko doesn't); insmod does not resolve deps
modprobe mac80211 || { echo "MAC80211_LOAD_FAILED"; exit 1; }
# clear both drivers off the SDIO function, whatever state a previous run left
rmmod rtl8xxxu 2>/dev/null
rmmod 8189es 2>/dev/null
if lsmod | grep -qE "^(rtl8xxxu|8189es)"; then
    echo "PRIOR_DRIVER_STILL_BOUND"
    restore_vendor
fi
insmod "$KO"; RC=$?
echo "INSMOD_RC=$RC"
sleep 4
echo "=== dmesg after probe ==="
dmesg
echo "=== modules ==="
lsmod | grep -E "rtl8xxxu|cfg80211" || echo "RTL8XXXU_NOT_LOADED"
echo "=== net ifaces ==="
ip -br link
if [ "$RC" -ne 0 ] || ! lsmod | grep -q "^rtl8xxxu" || ! ip -o link | grep -q "wlan"; then
    echo "PROBE_FAILED (module may be pinned [permanent] — reboot bench to clear)"
    restore_vendor
fi
echo "W3_SWAP_OK"
