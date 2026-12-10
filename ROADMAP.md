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
- **NEVER disrupt .178 (aml-p295-test) WiFi — it is that board's ONLY network path.**
  Reading info from it is fine; no rmmod/blacklist/reboot-for-wifi there.
- **NEVER touch .104** (production HA panel). **.197 WiFi is hardware-dead** — no tests.
- On .136: always keep a wired fallback; vendor ko stays installed (modules dir untouched),
  experiments run from /tmp with rmmod/insmod, auto-restore vendor driver on any failure.

## Checklist
- [ ] **W1 — SDIO glue survey**: confirm which rtl8xxxu SDIO plumbing exists upstream
      (rtl8xxxu_sdio.c landed with RTL8188FU support — check our 7.2 tree vs master;
      the 8188f.c here proves the pattern). Enumerate exactly what's missing for
      RTL8189ES: sdio device table entry, probe glue, chip-type wiring (0x8179 already
      recognized in core.c line ~7768), fw name mapping (rtlwifi/rtl8188efw.bin).
- [ ] **W2 — build**: rtl8xxxu.ko (+sdio) module-only build against rouge 7.2 worktree
      (reuse GE2D/HEVC build loop pattern), BTF-strip, vermagic check.
- [ ] **W3 — spike on .136**: blacklist-free runtime swap (rmmod 8189es; insmod patched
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
