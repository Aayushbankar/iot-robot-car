# IoT Robot Car — Checkpoints

Protocol: each checkpoint = verified milestone, evidence, docs touched.
Keep this file updated on every new milestone (documentation is mandatory).
**Session continuity: read [`LEDGER.md`](LEDGER.md) first** — full operating
context (board state, network history, power analysis, tooling, repos).

---

## CP-01 — Simple forward move (2026-10-24) ✅

**Milestone: web-commanded straight-line drive works end-to-end.**

### Docs / artifacts
- Sketch: [`rc_motor_test/rc_motor_test.ino`](rc_motor_test/rc_motor_test.ino)
- Circuit: [`circitu_dig_oct10.png`](circitu_dig_oct10.png) (current),
  [`circuit_digram_iteration_1.png`](circuit_digram_iteration_1.png) (v1)
- Root overview: [`README.md`](README.md)

### What is verified working
- `rc_motor_test` flashed on NodeMCU V3 (ESP8266): single HOLD button on
  `http://nodemcu.local` / `http://192.168.1.12` → **both motors forward**,
  release → stop.
- Wi-Fi joins in 2–3 s (STA: `Airtel_akas_0733`), mDNS `nodemcu.local`.
- NodeMCU LED: blinks while joining Wi-Fi, **blinks fast while driving**,
  OFF when idle.
- Signals reach L298N: motor power path + ENA/ENB + OUT3/OUT4 (right) and
  left channel all proven. Earlier "dead motors" was missing/unchecked
  D5–D8 → IN1–IN4 link, later the test page's single-shot GO.

### Bug that nearly broke the demo (kept as lesson)
- Page sent **one GO per press**; Wi-Fi RTT (measured up to 134 ms via
  DevTools) let the 200 ms failsafe fire mid-hold → motors died after ~2 s.
- Fix: re-send GO every **60 ms while held**, failsafe raised to **500 ms**,
  STOP on release / tab-hide / pagehide.

### Hardware state / rules
- Pins: TRIG D1, ECHO D2, IN1 D5, IN2 D6, IN3 D7, IN4 D8.
- **Battery OFF + USB ON** for flash/serial; **battery ON + USB out** for
  driving. Never both (L298N 5V→VIN backfeed risk).
- ENA/ENB shunts ON. 2×18650 (7.4 V) → L298N 12V/GND via switch.
- L298N power LED = rail only (not command-indicatable); NodeMCU LED is
  the command indicator.

---

## CP-02 — FWD / REV direction control (2026-10-24) ✅

**Milestone: reversible drive — both directions web-commanded and verified
on hardware.**

### Docs / artifacts
- Sketch: [`rc_motor_fwd_rev/rc_motor_fwd_rev.ino`](rc_motor_fwd_rev/rc_motor_fwd_rev.ino)
- Depends on CP-01 lessons (60 ms refresh + 500 ms failsafe), same wiring
  per [`circitu_dig_oct10.png`](circitu_dig_oct10.png).

### What is verified working
- Two hold buttons: **HOLD FWD** (green) and **HOLD REV** (red) on
  `http://nodemcu.local`.
- FWD pattern: D5=H/D6=L (left), D7=H/D8=L (right).
- REV pattern: D5=L/D6=H, D7=L/D8=H — each H-bridge pair swapped, both
  motors reverse.
- Release / tab-hide / pagehide → STOP; 500 ms failsafe; LED blinks while
  driving. Flash + bench-tested on NodeMCU (battery-only run).

### L298N drive logic reference
| IN1 | IN2 | Left motor |
|---|---|---|
| H | L | forward |
| L | H | reverse |
| H | H | brake |
| L | L | coast |

(IN3/IN4 identical for the right motor.)

---

## CP-03 — Multi-network bring-up + power diagnosis (2026-10-26) ✅

**Milestone: control page reachable from three different networks; floor-stall
root-caused (documented, fix pending).**

### Docs / artifacts
- Full context: [`LEDGER.md`](LEDGER.md) (§4 network journey, §6 power, §7 turns)
- Sketches: `rc_motor_fwd_rev_wifi/` (vivo at 5 GHz — unusable; 2.4 GHz works, see CP-04),
  `rc_motor_fwd_rev_gpmain/` (college — verified HTTP 200 cross-VLAN),
  `rc_motor_fwd_rev_patels/` (then current on board)
- Network rules derived: ESP8266 = 2.4 GHz only, WPA2-PSK only;
  portals don't block LAN HTTP; use raw IP outside home LAN.

### What is verified working
- `GP-MAIN` join → IP 192.168.18.224, laptop→ESP ping + **HTTP 200 (0.1 s)**
  across VLANs; captive-portal probes clean (`generate_204` → 204).
- `Patel's F15` (2.4 GHz) join → IP **10.197.7.58** (current firmware).
- Serial workflow proven for IP recovery (DTR-pulse reset script, §8 LEDGER).

### Power diagnosis (findings, fix open)
- On-floor stall while in-air runs fine + ESP alive → ranked: L298N thermal
  shutdown > mechanical load > shared-rail sag. Options A (separate battery),
  B (buck → VIN, recommended), C (TB6612 swap, real fix) analyzed in
  [`LEDGER.md`](LEDGER.md) §6. Next: blocks-test, rigid mounting, buck, TB6612.

### Turn theory (ready for firmware)
- LEFT pivot = L rev + R fwd (`L H H L`); RIGHT = mirror (`H L L H`);
  PWM arc turns need ENA/ENB shunts removed. Details: LEDGER §7.

---

## CP-04 — Low-lag WebSocket link + PWM speed (2026-12-13) ✅

**Milestone: 4-way tank control with variable speed, and a link that feels
instant from the phone (user-confirmed on hardware).**

### Docs / artifacts
- Sketch: [`rc_car_wifi_ws/rc_car_wifi_ws.ino`](rc_car_wifi_ws/rc_car_wifi_ws.ino)
  (repo copy sanitized — real hotspot credentials stay in the local build
  only, per LEDGER §9)
- Depends on CP-01/CP-02 lessons; LEDGER §2/§3/§4/§7/§10 updated

### What changed vs `rc_car_wifi`
- **Persistent WebSocket (:81)** replaces per-command HTTP: press/release =
  one tiny frame, no TCP/HTTP handshake; heartbeat 100 ms while held;
  WS disconnect = immediate STOP. HTTP `/drive` kept as fallback + beacon.
- **`WiFi.setSleep(false)`** — modem-sleep wake-up delays (baseline ping:
  53% loss, avg 714 ms, max 1655 ms) eliminated; 0% loss after.
- Bugfixes carried over: `handleDrive` now actually applies the command
  (original never called `applyCmd`); failsafe 500 ms (not the old 200 ms).
- **PWM speed:** ENA/ENB shunts OFF, ENA→D1, ENB→D2 `analogWrite` from the
  page SPEED slider (25–100%, default 80%). HC-SR04 disconnected from
  D1/D2 (remap in phase 3). D0 can't PWM; D3/D4 are boot-strap pins.
- Page shows live link state + measured ping latency (PING/PONG).

### Verified working
- Flashed on NodeMCU V3 (hash-verified), joins vivo hotspot at 2.4 GHz,
  page served at the DHCP IP; FWD/REV/LEFT/RIGHT + speed confirmed working
  from the phone ("instant" feel vs the HTTP build's lag).
- Note: laptop-side ping/HTTP timings to the board (~500 ms uniform) were
  traced to the *laptop's* Wi-Fi power-save buffering via the phone AP
  (gateway ping showed the same jitter) — not the ESP link. The phone
  (AP-resident) control path is the fast one; trust the on-page ms readout.

---

## Current state & Next

- **On board now:** `rc_car_wifi_ws` local vivo build (CP-04: 4-way + PWM speed + WS link).
- **Authoritative open-items list:** [`LEDGER.md`](LEDGER.md) §10 — floor-stall
  fixes (buck/TB6612), PWM arc turns (independent L/R duty), then HC-SR04
  phase 3 (sensor needs pin remap — D1/D2 now drive ENA/ENB).

## Full sketch inventory
| Sketch | Status |
|---|---|
| `rc_motor_fwd_rev` | FWD/REV hold buttons (CP-02, superseded by CP-04) |
| `rc_motor_test` | forward-only hold test (CP-01) |
| `rc_car_wifi_ws` | **current on board** — 4-way + PWM speed, WebSocket link (CP-04) |
| `rc_car_wifi` | full tank control (superseded by `rc_car_wifi_ws`; had unapplied-command bug) |
| `hcsr04_v3` | ultrasonic autonomy (validated earlier) |
| `hw_diag_test` | 8-phase hardware diag (validated earlier) |
| `hcsr04_l298n_test`, `hcsr04_l298n_v2`, `hcsr04_test` | earlier stages |
| `rc_robot` / `rc_remote` | ESP-NOW variants, retired (no ESP32) |
