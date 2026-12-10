# RTL8189ES mainline WiFi (rtl8xxxu SDIO port) — Unattended Work Roadmap

Loop: `wifi-work-loop`. Each tick: read this + skill `amlogic-tvbox-bringup`, do ONE
bounded step, update checklist + worklog, commit+push (remote `forgejo`, branch `main`).
Journal: append one line per meaningful action to /home/qvy/work-journals/wifi.log.

Target chip: **Realtek RTL8189ES** — SDIO `0x024c:0x8179`, 1×1 802.11n 2.4 GHz.
Present on EVERY board in the fleet (census 2026-12-10). Current driver: out-of-tree
vendor `8189es` (1.3 MB code dump, known oops class: cfg80211_ch_switch_notify NULL).

Goal ("ungodly good"): in-tree quality support via **rtl8xxxu** — stable (zero oops,
24 h soak), at-least-vendor performance (iperf3 parity), proper PM, upstream-merged.

## Board safety rules (NON-NEGOTIABLE)
- **Test bench: .136 (aml-rouge-d) ONLY** — wired eth is its lifeline, WiFi is spare.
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
- [ ] **W3b — fix SDIO bring-up**: (1) query sdio_func->cur_blksize/max_blksize instead of hardcoding 4096; (2) RTL8188E SDIO power-on sequence per vendor hal (SDIO CSR local-clock enable + chip PMIC reg before FIFO access); (3) retry spike. LOG EVERY SPIKE ATTEMPT IN JOURNAL — W3 ran unlogged, do not repeat.: blacklist-free runtime swap (rmmod 8189es; insmod patched
      rtl8xxxu from /tmp). PASS = wlan0 appears, scan finds networks, associate to test
      AP, DHCP over WiFi. Auto-restore vendor ko on any step failure.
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
