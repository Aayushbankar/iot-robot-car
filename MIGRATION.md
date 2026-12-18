# Migration: NodeMCU → ESP32-CAM + Arduino Uno

**Date:** 2026-12-18  
**Reason:** NodeMCU V3 (ESP8266) burned out  
**New architecture:** ESP32-CAM (brain + WiFi + camera + web UI) + Arduino Uno (motor driver)

---

## Hardware Changes

### Old (NodeMCU only)
| NodeMCU Pin | Function |
|-------------|----------|
| D5 (GPIO14) | L298N IN1 (left dir) |
| D6 (GPIO12) | L298N IN2 (left dir) |
| D7 (GPIO13) | L298N IN3 (right dir) |
| D8 (GPIO15) | L298N IN4 (right dir) |
| D1 (GPIO5)  | L298N ENA (left PWM) |
| D2 (GPIO4)  | L298N ENB (right PWM) |

### New: Arduino Uno → L298N (muscle)
| Uno Pin | L298N | Function |
|---------|-------|----------|
| D5 | IN1 | Left motor direction |
| D6 | IN2 | Left motor direction |
| D7 | IN3 | Right motor direction |
| D8 | IN4 | Right motor direction |
| D9 (PWM) | ENA | Left speed (shunt OFF) |
| D10 (PWM) | ENB | Right speed (shunt OFF) |
| GND | GND | Common ground |
| 5V | 5V | Optional: power Uno from L298N |

### New: ESP32-CAM → Arduino Uno (brain link)
| ESP32-CAM | Arduino Uno | Notes |
|-----------|-------------|-------|
| GPIO 17 (TX2) | Pin 0 (RX) | **1k/2k voltage divider** (3.3V → 5V) |
| GPIO 16 (RX2) | Pin 1 (TX) | **1k/2k voltage divider** (5V → 3.3V) |
| GND | GND | Common ground |
| 5V | 5V pin | Power ESP32-CAM from Uno |

### Voltage Divider (ESP32 → Uno)
```
ESP32 GPIO 17 ----[1kΩ]----+----[2kΩ]---- GND
                           |
                        Uno Pin 0 (RX)
```
Same for ESP32 GPIO 16 → Uno Pin 1 (TX).

---

## Power Architecture
```
3×18650 (11.1V) ──[switch]──► L298N 12V/GND
                                    │
                                    ├──► Motors (OUT1-4)
                                    ├──► L298N 5V regulator ──► Uno 5V pin (or barrel jack)
                                    │                           │
                                    │                           └──► ESP32-CAM 5V pin
                                    │
                                    └──► Common GND (Uno, ESP32-CAM, battery −)
```

---

## Firmware

### 1. Arduino Uno — `uno_motor_driver/uno_motor_driver.ino`
- Listens on hardware Serial (115200) at pins 0/1
- Protocol: `FWD:80\n`, `REV:60\n`, `LEFT:70\n`, `RIGHT:70\n`, `STOP:0\n`
- Short form: `F`, `B`, `L`, `R`, `S`
- 500ms failsafe (stops if no command)
- Replies `OK` / `ERR`

### 2. ESP32-CAM — `esp32cam_car/esp32cam_car.ino` (to be flashed)
- Camera: QVGA (320×240) JPEG stream at `/stream`
- WiFi STA, `WiFi.setSleep(false)` for low latency
- HTTP :80 serves control page with embedded camera stream
- WebSocket :81 for low-latency control (frames like `FWD:80`)
- Serial2 (GPIO 17/16) → forwards commands to Uno
- 500ms failsafe, WS disconnect = instant STOP
- mDNS: `http://esp32cam.local`

---

## Control Page Features (ESP32-CAM)
- Live camera stream (`<img src="/stream">`)
- 4-way tank controls: FWD / REV / LEFT / RIGHT / STOP
- Speed slider (25–100%)
- Connection status + ping latency
- Touch/pointer friendly (hold to drive, release to stop)
- Pagehide/visibilitychange → sends STOP beacon

---

## Test Tools

### CLI Script
```bash
~/drive.py FWD 80    # forward 80%
~/drive.py L 70      # left pivot 70%
~/drive.py REV 60    # reverse 60%
~/drive.py STOP      # stop
~/drive.py S         # short stop
```

### TUI (WASD control)
```bash
newgrp dialout
python3 /home/legion/college/iot-robot-car/drive_tui.py
```
Controls: W/A/S/D = drive, SPACE = stop, +/- = speed, Q = quit

---

## Flash Commands

### Arduino Uno
```bash
/home/legion/.local/bin/arduino-cli compile --clean --fqbn arduino:avr:uno uno_motor_driver
/home/legion/.local/bin/arduino-cli upload -p /dev/ttyUSB0 --fqbn arduino:avr:uno uno_motor_driver
```

### ESP32-CAM (when ready)
```bash
# Board: "AI Thinker ESP32-CAM" or "ESP32 Wrover Module"
# Partition: Huge APP (3MB No OTA / 1MB SPIFFS)
# PSRAM: Enabled
/home/legion/.local/bin/arduino-cli compile --clean \
  --fqbn esp32:esp32:esp32cam:PartitionScheme=huge_app,PSRAM=enabled \
  esp32cam_car

/home/legion/.local/bin/arduino-cli upload -p /dev/ttyUSB1 \
  --fqbn esp32:esp32:esp32cam:PartitionScheme=huge_app,PSRAM=enabled \
  esp32cam_car
```

---

## Wiring Checklist
- [ ] L298N ENA/ENB jumpers **OFF**
- [ ] L298N 5V jumper **ON**
- [ ] Uno D5→IN1, D6→IN2, D7→IN3, D8→IN4
- [ ] Uno D9→ENA, D10→ENB
- [ ] Uno GND ↔ L298N GND ↔ Battery −
- [ ] Battery + → switch → L298N 12V
- [ ] ESP32-CAM GPIO 17 → 1k/2k divider → Uno Pin 0 (RX)
- [ ] ESP32-CAM GPIO 16 → 1k/2k divider → Uno Pin 1 (TX)
- [ ] ESP32-CAM GND ↔ Uno GND
- [ ] ESP32-CAM 5V ← Uno 5V pin

---

## Next Steps
1. ✅ Arduino Uno flashed & tested via serial (all commands return OK)
2. ⏳ Wire ESP32-CAM to Uno (Serial2 + voltage dividers)
3. ⏳ Flash ESP32-CAM with `esp32cam_car.ino`
4. ⏳ Test full system: web UI → camera stream + WASD control → motors respond
5. ⏳ Add HC-SR04 on Uno (optional, for phase 3 obstacle avoidance)