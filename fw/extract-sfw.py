#!/usr/bin/env python3
"""Extract array_mp_8188e_s_fw_nic (RTL8189ES SDIO firmware) from the GPL
vendor driver into a raw .bin suitable for linux-firmware
(rtlwifi/rtl8188esfw.bin).

usage: extract-sfw.py <vendor-ref/hal/rtl8188e/hal8188e_s_fw.c> <out.bin>
"""
import re
import sys

src, dst = sys.argv[1], sys.argv[2]
text = open(src).read()
m = re.search(r"u8\s+array_mp_8188e_s_fw_nic\[\]\s*=\s*\{(.*?)\n\};", text, re.S)
if not m:
    sys.exit("array_mp_8188e_s_fw_nic not found")
bytes_ = [int(x, 16) for x in re.findall(r"0[xX][0-9a-fA-F]{2}", m.group(1))]
data = bytes(bytes_)
open(dst, "wb").write(data)
sig = int.from_bytes(data[0:2], "little")
print(f"wrote {dst}: {len(data)} bytes, signature 0x{sig:04x}")
assert sig & 0xFFF0 == 0x88E0, "unexpected firmware signature"
