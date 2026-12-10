# RTL8189ES mainline WiFi (rtl8xxxu SDIO port) — Unattended Work Roadmap

Loop: `wifi-work-loop`. Each tick: read this + skill `amlogic-tvbox-bringup`, do ONE
bounded step, update checklist + worklog, commit+push (remote `forgejo`, branch `main`).
Journal: append one line per meaningful action to /home/qvy/work-journals/wifi.log.

**⏸ PAUSED 2026-12-10 22:44 by user order** — all fleet boards dedicated to HEVC.
W3c (1-bit bus-width DTB test on .136) shelved: .136 RTL8189ES proven HW-DEAD (SDIO data
phase dead both directions, vendor driver fails too) and .136 has NO UART tap → no recovery
path, so the test cannot run unattended. Resume options (user decision): (a) wire ch340 UART
to .136, (b) nominate another bench board, (c) shelve W3c — port work W1–W3b stands regardless.

Target chip: **Realtek RTL8189ES** — SDIO `0x024c:0x8179`, 1×1 802.11n 2.4 GHz.
Present on EVERY board in the fleet (census 2026-12-10). Current driver: out-of-tree
vendor `8189es` (1.3 MB code dump, known oops class: cfg80211_ch_switch_notify NULL).

Goal ("ungodly good"): in-tree quality support via **rtl8xxxu** — stable (zero oops,
24 h soak), at-least-vendor performance (iperf3 parity), proper PM, upstream-merged.

## Board safety rules (NON-NEGOTIABLE)
- **Test bench: .136 (aml-2) ONLY** — wired eth is its lifeline, WiFi is spare.
- **NEVER disrupt .178 (aml-rouge-p295) WiFi — it is that board's ONLY network path.**
  Reading info from it is fine; no rmmod/blacklist/reboot-for-wifi there.
- **NEVER touch .104** (production HA panel). **.197 WiFi is hardware-dead** — no tests.
- On .136: always keep a wired fallback; vendor ko stays installed (modules dir untouched),
  experiments run from /tmp with rmmod/insmod, auto-restore vendor driver on any failure.

## Checklist
- [x] **W1 — SDIO glue survey**: DONE 2026-12-10 → `docs/w1-sdio-glue-survey.md`.
      Key corrections to original recon: **rtl8xxxu_sdio.c does NOT exist
      upstream** (RTL8188FU series merged USB-only; we are first — mirror
      rtw88/sdio.c instead). core.c:7768 `0x8179` is the USB RTL8188FU
      product ID (number collision), not our chip. RTL8189ES = **RTL8188E
      gen1 on SDIO** → template is `rtl8188eu_fops` (8188e.c), reusable
      near-verbatim. Real gap = bus-ops abstraction + SDIO glue (~600-900
      lines) + **separate SDIO firmware blob** (vendor `array_mp_8188e_s_fw_nic`,
      19206 B, GPL → extract to rtlwifi/rtl8188esfw.bin).
- [x] **W2 — build**: rtl8xxxu.ko (+sdio) module-only build against rouge 7.2 worktree
      (reuse GE2D/HEVC build loop pattern), BTF-strip, vermagic check.
      DONE 2026-12-10 → `src/rtl8xxxu/` port tree + `scripts/build-ko.sh` +
      `fw/rtl8188esfw.bin` (extracted, 19206 B, sig 0x88e3).
      Shipped: `rtl8xxxu_bus_ops` (6 reg primitives + write_block) with USB
      impl in core.c and new `rtl8xxxu_sdio.c` (gen1 cmd-addr encoding
      `(dev<<13)|off`, WLAN IOREG=dev8 mask 0x7FFF, byte-wise cmd52 io,
      cmd53 write_block for the FW FIFO @0x1000, probe/remove,
      sdio 024c:8179 → rtl8188eu_fops). core.c probe split into
      `rtl8xxxu_alloc_hw/core_probe/core_remove`; `rtl8xxxu_start` returns
      -EOPNOTSUPP for SDIO (data path = W3); 8188e.c fw name bus-aware +
      0x52 SDIO phy value (0x0007e4dd). Build verified: vermagic
      7.2.15-edge-meson64, all 101 undefined syms exported by tree,
      zero modpost warnings, BTF stripped.
      GOTCHA (fixed): olddefconfig/syncconfig MUST pass
      `CROSS_COMPILE=aarch64-linux-gnu-` — without it cc-option Kconfig
      tests run against host x86 gcc and silently drop
      STACKPROTECTOR_PER_TASK + DEBUG_INFO_BTF from the shared worktree
      .config (breaks every later module build in that tree with
      `__stack_chk_guard undefined`).
- [x] **W3 — spike on .136 — EXECUTED 20:00, FAILED at fw-download step**: probe reached FW FIFO write, cmd53 write_block(0x1000,4096) -> -84 ILSEQ. Vendor ko auto-restored, wlan0 intact.
- [x] **W3b — fix SDIO bring-up**: DONE as far as possible 2026-12-10 — transport
      fixed + bench board verdicted HW-DEAD; see W3c.
      (1)+(2) implemented: write_block now replicates the vendor transport
      EXACTLY (decoded from vendor-ref: hal/rtl8188e _BlockWrite -> rtw_write32
      -> sdio_write32 -> _sd_write32): 4-byte byte-mode cmd53 chunks
      (kernel sdio_writel == sdio_memcpy_toio(4)), 8 retries per chunk
      (vendor SD_IO_TRY_CNT), cmd52 byte-wise tail. Probe keeps exit_suspend
      (RSV_CTRL unlock + local IPS exit) + EFuse LDO power sequence — those
      WORKED (efuse/chip-id/MAC all read correctly: RTL8188EU rev D,
      MAC fc:20:04:4c:02:79, fw sig 0x88e3 parsed).
      (3) spike retried x2 on .136 — STILL fails: every data-phase write
      CRC-errors (-EILSEQ = meson-mmc IRQ_CRC_ERR) even at 4B+8-retry.
      DIAG probe knob added: cmd53 byte-mode READ of IOREG@0x0000 = -110
      TIMEOUT (card never drives data lines). cmd50/52 (no data phase) fine.
      => data phase dead BOTH directions.
- [ ] **W3c — BENCH DECISION (USER)**: .136 RTL8189ES is hardware-dead, NOT a
      driver problem. Evidence: (a) our probe: cmd50/52 OK, cmd53 read timeout,
      cmd53 write CRC-fail at 4B+8-retry; (b) VENDOR 8189es equally broken on
      clean boot: ip link up = EPERM (ndo_open -> rtw_hal_init -> fw_dl fail),
      MAC randomized every boot (vendor efuse path failing), bFWReady watchdog;
      (c) same PCB family works elsewhere (vendor WiFi proven on .178-class
      boards) => per-board hardware fault, same class as .197.
      NOT distinguishable without a 1-bit bus-width DTB test (would prove
      DAT1-3 unwired variant vs dead chip+SDIO engine) — but .136 has no
      serial tap and NO remote recovery path if the DTB edit bricks boot =>
      refused unattended per 'never lock yourself out'.
      Options for user: (a) wire UART to .136 (then 1-bit test is safe-ish:
      DTB backup + u-boot manual booti recovery), (b) accept .136 as dead and
      name a different bench — NOTE: fleet currently has NO healthy WiFi bench
      candidate (.178 down+off-limits as only-network, .104 production
      off-limits, .197 wifi-dead, .127 dark, .80/.174 down 2026-12-10 night),
      (c) shelve WiFi port until hardware. Code side is READY: vendor-faithful
      transport committed; first spike on a healthy board = W3 retry.
- [x] **W3d — vendor-parity audit of SDIO bring-up + FW download** (offline,
      bench-dead workaround while W3c awaits user): DONE 2026-12-10.
      Decoded the full vendor RTL8188E SDIO pre-download sequence
      (hal/rtl8188e/sdio/sdio_halinit.c `_CardEnable`/`_InitPowerOn_8188ES`,
      Hal8188EPwrSeq.c flow tables, rtl8188e_hal_init.c `_WriteFW`/`_PageWrite`/
      `_BlockWrite`). Findings:
      (a) FW page protocol already OK in rtl8xxxu — `download_firmware` sets
          page bits at MCUFWDL+2 like vendor `_PageWrite`, and vendor SDIO
          `_BlockWrite` = 4-byte write32 loop = our transport exactly.
      (b) GAP FIXED: vendor runs full MAC-side card-enable flow before FW
          download — our exit_suspend only did the SDIO-local HSUS(0x86) part.
          Now replicates Rtl8188E_NIC_ENABLE_FLOW MAC steps (poll 0x04[17],
          BB reset 0x02[1:0], schmitt 0x24[23], HWPDN off 0x04[15], WL-suspend
          off 0x04[12:11], SW power-on pulse 0x04[8]+poll, LDO normal 0x20[20])
          — all cmd52 byte accesses, vendor-identical.
      (c) GAP FIXED: new `pre_fw_download` bus_ops hook (core.c calls it after
          MCUFWDL csum reset, vendor position) — SDIO impl writes local
          TX_CTRL(0x0000)=0x02 (Rx DMA timer masking) + HRPWM1(0x0080)=0.
      (d) VERIFIED no gap: REG_CR SDIO CALTMR bit10 already set by rtl8xxxu
          8188e init_device; no async-RX-ctrl init exists on 8188E (that's
          8723D+ parts).
      Build clean (vermagic 7.2.15-edge-meson64), checkpatch 0/0 on
      rtl8xxxu_sdio.c. First healthy-board spike = W3 retry with full parity.
- [ ] **W4 — perf**: iperf3 up/down + CPU% vs vendor driver, same AP same distance.
      Target: ≥ parity (radio is 1×1 n2.4 — physics caps ~40 Mbps real).
- [ ] **W5 — stability**: 24 h soak on .136 (recurring scan+assoc+iperf cycles,
      suspend/resume ×20). PASS = zero oops/warnin in dmesg, zero wedges.
- [ ] **W6 — upstream series**: patch against rtl8xxxu master (SDIO ID + glue + any
      fixes found), checkpatch 0/0, commit msg with perf+soak evidence, cover letter
      CC Ping-Ke Shih <pkshih@realtek.com> + linux-wireless — posting = user decision.

## Worklog
- 2026-12-10 17:05 — project created (user greenlight: "ungodly good"). Recon done:
  8188e.c present, 0x8179 chip recognized in core.c, 8188f.c = SDIO pattern proof,
  rtl8188efw.bin in linux-firmware. Fleet chip census: uniform RTL8189ES.
- 2026-12-10 17:15 — **W1 complete** (docs/w1-sdio-glue-survey.md). Two recon
  assumptions falsified: no rtl8xxxu_sdio.c upstream ever (USB-only driver;
  prior art = rtw88/sdio.c), and core.c 0x8179 = USB RTL8188FU ID collision.
  RTL8189ES confirmed = RTL8188E gen1 + SDIO (vendor hal/rtl8188e/sdio/,
  live .136 CIS 0x024c:0x8179 class 0x07). SDIO needs its own FW blob
  (s_fw_nic 19206 B, GPL-extractable). Port surface: bus-ops abstraction +
  rtl8xxxu_sdio.c + rtl8188es_fops + Kconfig/Makefile. Next: W2 skeleton build.
- 2026-12-10 17:45 — **W2 complete** (skeleton builds clean). Port tree
  `src/rtl8xxxu/` established as source of truth; `scripts/build-ko.sh`
  syncs it into the rouge worktree, enables RTL8XXXU_SDIO (with the
  CROSS_COMPILE gotcha fixed) and produces `out/rtl8xxxu-sdio.ko`
  (vermagic 7.2.15-edge-meson64, sdio alias v024Cd8179, all symbols
  resolved, BTF stripped). SDIO glue = cmd52 byte-wise reg io + cmd53
  write_block (FW FIFO path); probe runs the full common path
  (identify/efuse/fw-load/init_device/register_hw) with start guarded.
  Shared worktree .config verified byte-equal vs board /proc/config.gz
  after repair. Next: W3 spike on .136 (load module, expect wlan iface
  appear; vendor ko untouched).
- 2026-12-10 21:0x-22:1x — **W3b executed, verdict = bench HW-DEAD**: rebuilt from
  c58c33f fixes; spike#1 still -84 at random offsets (320/192/0/128 B in) => not
  deterministic protocol rejection. Traced -84 to meson-mmc IRQ_CRC_ERR (real bus
  CRC). Decoded vendor transport from vendor-ref (4B byte-mode cmd53 + SD_IO_TRY_CNT=8
  retries + cmd52 tail; kernel sdio_writel==memcpy_toio(4)); implemented it; spike#2
  STILL -84 on first 4B chunk even with 8 retries. Clean-boot vendor baseline on .136:
  vendor itself broken (open=EPERM via rtw_hal_init fw_dl, random MAC per boot,
  bFWReady watchdog). Spike#3 DIAG knob: cmd53 read IOREG@0 = -110 timeout => data
  phase dead both directions; cmd50/52 OK. VERDICT: .136 RTL8189ES hardware fault
  (class: .197). 1-bit bus-width DTB test could discriminate but .136 has no serial
  => no recovery path => not attempted unattended. W3c = user decision.
  FLEET WATCH 21:52: .174/.178/.127/.80/.67 ping-dead (.104/.197/.136/router/fatbird
  OK) — reported to user; nothing touched by this project.
- 2026-12-10 22:2x-23:0x — **W3d executed (offline, bench still dead)**: full
  vendor-parity audit of RTL8188E SDIO pre-FW-download sequence vs vendor-ref.
  Fixed two real gaps: MAC-side card-enable flow (Rtl8188E_NIC_ENABLE_FLOW
  CARDEMU_TO_ACT steps) added to exit_suspend; new pre_fw_download bus_ops hook
  (TX_CTRL=0x02 + HRPWM1=0, vendor position in download sequence). Verified FW
  page protocol + 4B transport already vendor-exact; REG_CR CALTMR already set.
  Build clean, checkpatch 0/0. Fleet watch: .174/.178/.127/.80/.67 still down;
  .136/.197 wired up. W3c user decision still pending.
