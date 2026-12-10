# W1 — SDIO glue survey (RTL8189ES → rtl8xxxu)

Done: 2026-12-10 (wifi-work-loop tick 1). Sources: rouge 7.2 worktree
(`~/Downloads/aml-x96q-rouge-905l/cache/sources/linux-kernel-worktree/7.2__meson64__arm64`),
upstream git.kernel.org tree listing, vendor driver clone `vendor-ref/`
(github.com/jwrdegoede/rtl8189ES_linux), live bench .136.

## 1. Chip identity — corrected understanding

- **RTL8189ES is the SDIO variant of RTL8188E (gen1 architecture).** Proof:
  vendor driver builds it from `hal/rtl8188e/` with `CONFIG_SDIO_HCI`
  (`rtl8188es_*` entry points), and `8188e.c:234` in rtl8xxxu itself carries
  the hint `{0x52, 0x0007e49d} /* Set to 0x0007e4dd for SDIO */`.
- Live bench .136 confirms the card: SDIO func `mmc2:0001:1`,
  vendor=0x024c device=0x8179 class=0x07; vendor `8189es` ko drives it
  (wlan0/wlan1 present, DOWN; wired end0 is the lifeline).
- **ROADMAP recon correction #1:** `rtl8xxxu_sdio.c` does NOT exist upstream.
  Verified: absent from torvalds master tree listing, from this 7.2 worktree,
  and from the bare repo's `linux-6.12.y`/`linux-7.3.y` branches; no such file
  ever existed in the history (`git log --all -- rtl8xxxu_sdio.c` = empty).
  The RTL8188FU series (Kalle, Apr 2024, rename commit 028fa281712d) merged
  **USB-only**. There is no unmerged SDIO series found on patchwork/web —
  we are first, so W6 designs the abstraction from scratch.
- **ROADMAP recon correction #2:** `case 0x8179` at core.c:7768 is the
  **USB** product ID of RTL8188FU (0x0bda:8179) inside `rtl8xxxu_probe
  (struct usb_interface*)` — a number collision, NOT our SDIO chip being
  recognized. The right chip template is `rtl8188eu_fops` in **8188e.c**,
  not 8188f.c.

## 2. What rtl8xxxu already gives us

- `8188e.c` (RTL8188EU): identify_chip, EFUSE read/parse, BB/RF init tables,
  firmware load sequence (8051 halt/load/reset via local-bus mailbox),
  RX desc parse (`RXREPORT` layout — vendor SDIO uses the *same* struct),
  TX desc fill (32-byte gen1 desc), power_on/off via PHY status sequences.
  All of this is bus-independent register programming.
- `core.c` gen1 common: mac_init, rate mask, channel config, led, scan/assoc
  reporting — bus-independent except the IO calls.

## 3. What is missing (the actual port surface)

1. **IO bus abstraction.** `rtl8xxxu_read8/write8/readN/writeN` are hardcoded
   to `usb_control_msg` on `priv->udev`; core.c has ~121 usb touchpoints
   (bulk URB RX, interrupt-URB TX report, usb_anchor lifecycle). Need a
   `rtl8xxxu_bus_ops` indirection (io r/w blocks, start/stop, tx submit,
   irq setup) with two impls: existing USB (rtl8xxxu_usb.c) + new SDIO.
   Smallest viable spike alternative for W3: keep core USB-shaped but swap
   only the 4 io primitives + RX/TX paths behind `CONFIG_RTL8XXXU_SDIO`.
2. **SDIO glue (`rtl8xxxu_sdio.c`)**: `sdio_driver` + id table
   `{SDIO_DEVICE_CLASS(SDIO_CLASS_WLAN), 0x024c, 0x8179, ...}`; probe:
   `sdio_reset_comm` → `sdio_enable_func` → `sdio_claim_irq`; block-size
   negotiation; surprise-removal guards. **In-tree pattern to mirror:
   `drivers/net/wireless/realtek/rtw88/sdio.c`** — same SDIO-local block,
   same FIFO/queue model, merged & maintained (RTL8703B/RTL8723DS).
3. **SDIO address map** (RTL8188E uses the RTL8723A-style command encoding,
   `HalSdioGetCmdAddr8723ASdio` in vendor `hal/rtl8188e/sdio/sdio_ops.c`):
   cmd addr = (device_id << 13) | offset; devices: 0=SDIO_LOCAL,
   3=TX_EXQ, 4/5/6=TX HIQ/MIQ/LOQ FIFO, 7=RX FIFO, 8=WLAN ioreg (the
   familiar 16-bit MAC/BB/RF space — rtl8xxxu's existing `addr` values map
   1:1 onto device 8). SDIO-local regs (identical offsets in rtw88/sdio.h,
   base 0x10250000): TX_CTRL@0x00, HIMR@0x14, HISR@0x18, RX0_REQ_LEN@0x1C,
   FREE_TXPG@0x20, FIRMWARE_FIFO@0x10270000.
4. **Data paths.**
   - RX: SDIO IRQ → HISR RX_REQUEST → read RX0_REQ_LEN (2 B) →
     `sdio_memcpy_fromio` from RX FIFO → strip 4-byte HWM header →
     existing `rtl8188e_parse_rx_desc` reusable verbatim.
   - TX: poll FREE_TXPG → prepend 4-byte HWM + 32-byte txdesc →
     `sdio_memcpy_toio` to queue FIFO → poke TX_CTRL. No C2H TX-report
     over SDIO gen1 — drop the interrupt-URB report path for SDIO.
5. **Firmware — separate blob.** SDIO uses `array_mp_8188e_s_fw_nic`
   ("s" = SDIO), **19 206 bytes**, ≠ `rtlwifi/rtl8188eufw.bin` which
   8188e.c:575 requests. Vendor file carries Realtek GPL header →
   redistributable; extract to `rtlwifi/rtl8188esfw.bin` for linux-firmware
   (W6 deliverable). rtl8xxxu fw-name must become bus-aware.
6. **Kconfig/Makefile**: `RTL8XXXU` currently `depends on USB`; add
   `config RTL8XXXU_SDIO bool "SDIO bus support" depends on SDIO` +
   `rtl8xxxu_sdio.o` object wiring (rtw88 splits rtw88_sdio as its own
   module — same shape works here).
7. **Chip fops**: new `rtl8188es_fops` derived from `rtl8188eu_fops` with
   SDIO power_on additions (SDIO-local HIMR init, TX_CTRL reset), SDIO fw,
   no usb_quirks, burst/aggregation tuned for SDIO block size.

## 4. Risks / watch-items

- 8051 fw-download over SDIO mailbox (FIRMWARE_FIFO 0x10270000) — verify
  handshake identical to USB (vendor `sdio_ops.c` fw download path).
- EFUSE bit-bang over SDIO works but is slow (same regs, per-bit IO) —
  acceptable at probe time only.
- SDIO clocks on meson-gx sd_emmc_a: check max-frequency in board DTS;
  RTL8189ES spec supports SDR25/50 — start conservative (25 MHz).
- Power management (HRPWM/CPWM + SDIO suspend) deliberately deferred to
  post-W5; vendor driver also runs without it.
- `0x52` PHY reg (SDIO vs USB value, 8188e.c:234) is the one known
  register-value divergence found so far — grep vendor tables for more
  during W2.

## 5. Verdict

Port is **feasible and well-bounded**: chip logic (8188e.c) is reusable
almost verbatim; the new work is one bus-ops abstraction + one SDIO glue
file (~600-900 lines, pattern-matched from rtw88/sdio.c) + one firmware
blob extraction. No spec reverse-engineering needed — vendor driver is
GPL ground truth for every RTL8188ES-specific sequence.

Next (W2): module-only build of rtl8xxxu against the 7.2 worktree with a
first SDIO glue skeleton (probe + io primitives + fw load), no functional
RX/TX yet.
