# ESP32 OBD-II Logger: read-only car telemetry with an AI co-pilot

This project turns an **ESP32-S3** and a **~$5 CAN transceiver** into an OBD-II data logger.

- It reads RPM, coolant temperature, fuel trims, oxygen sensors, voltage and more from your car's OBD port.
- It saves one timestamped CSV per drive.
- It alerts you on your laptop when something goes out of range.
- It reads trouble codes, pending codes, per-cylinder misfire counters, the VIN and the calibration ID.

It is also built to work **with an AI assistant**: Claude Code, or any assistant that can run commands on your computer. The assistant reads the CSV **while you drive** and explains what it sees in plain language. The prompts are ready to copy in [`docs/AI_PROMPTS.md`](docs/AI_PROMPTS.md).

Tested on a 2007 Toyota FJ Cruiser (1GR-FE V6). It should work on most cars that use CAN on the OBD port, which in practice means most cars from about 2008 on.

---

## ⚠️ Safety first (read this)

The firmware is **read-only by design**. Every request it sends goes through a single function, and that function has a **whitelist** of OBD services:

| Service | What it does | Allowed? |
|---|---|---|
| 0x01 | Live data (RPM, temperatures, trims…) | ✅ |
| 0x03 | Read stored trouble codes | ✅ |
| 0x06 | On-board monitor test results (misfire counters) | ✅ |
| 0x07 | Read pending trouble codes | ✅ |
| 0x09 | Vehicle info (VIN, calibration ID) | ✅ |
| 0x04 | **Clear trouble codes** | ❌ blocked |
| 0x08, 0x2F, 0x31 | Active tests / actuator control | ❌ blocked |
| 0x10, 0x27, 0x2E, 0x34… (UDS) | Sessions, security access, writes, reprogramming | ❌ blocked |

The only other frame the firmware ever sends is the ISO-TP *flow control* frame (`0x30`). It is not a service: it is part of the transport layer, and the ECU needs it to send long answers such as the VIN.

**Rules:**

1. **Always** start with `01_sniffer`. It puts the CAN controller in `LISTEN_ONLY`, so it physically cannot transmit.
2. Never reprogram the ECU. If you ask an AI to change the code, make it keep the whitelist. The prompts in this repo already require that.
3. Don't look at a screen while driving. Alerts beep, and the AI reports back; **you just drive**.
4. This is **not a replacement for a mechanic**. It gets you to the shop with data.

---

## 🛒 Bill of materials

| Part | Notes | Approx. price |
|---|---|---|
| **Waveshare ESP32-S3-Zero** | Any ESP32 with a TWAI (CAN) controller works: S3, C3 or the classic ESP32. The Zero is tiny and has USB-C and an RGB LED on GPIO21. | $5–8 |
| **SN65HVD230 module** (3.3 V CAN transceiver) | **Don't use an MCP2515 or a 5 V TJA1050.** This one connects straight to the ESP32 with no level shifting. | $2–4 |
| **OBD-II male plug or pigtail** (16 pins) | An "OBD-II to open wires" cable is the easiest option. | $3–6 |
| Dupont or 26 AWG wire, soldering iron, heat-shrink | | |
| USB-C cable to your laptop | The ESP32 is **powered from USB**, not from the car. | |
| Optional: a 3D printer | For the case in [`enclosure/`](enclosure/). | |

Tools: a multimeter, to check continuity and the bus resistance.

---

## 🔌 Wiring

### OBD-II port (looking at the car's socket, usually under the steering wheel)

```
  ┌───────────────────────────────┐
   \  1   2   3   4   5   6   7   8 /
    \ 9  10  11  12  13  14  15  16/
     └───────────────────────────┘
  4 = chassis ground     6  = CAN-H
  5 = signal ground     14  = CAN-L
 16 = +12 V battery (do NOT use it here; leave it insulated)
```

### Diagram

```
 OBD-II port                  SN65HVD230                ESP32-S3-Zero
 ───────────                  ──────────                ─────────────
 pin 6  (CAN-H) ───────────── CANH
 pin 14 (CAN-L) ───────────── CANL
 pin 4/5 (GND)  ───────────── GND ─────────────────────── GND
                              3V3 ─────────────────────── 3V3
                              CTX ─────────────────────── GPIO4  (TX)
                              CRX ─────────────────────── GPIO5  (RX)
 pin 16 (+12V)  ✖ insulated                                USB-C ── laptop
```

- **CTX goes to TX and CRX goes to RX.** They are not crossed: the module is labelled from the MCU's side.
- **A common ground is required.** Without the OBD ground, CAN will not work.
- Insulate pin 16 properly: it carries 12 V straight from the battery.

### The 120 Ω resistor (bus termination)

The car's CAN bus is **already terminated**, with two 120 Ω resistors inside the car. With the ignition off you should read **about 60 Ω** between pins 6 and 14.

- Many SN65HVD230 modules have a 120 Ω resistor soldered on, marked "121". Ours had none, and it worked without adding one.
- If yours has one and your cable is short, it usually works anyway. If you see bus errors, try removing it.

---

## 💻 Software

### 1. Install the tools

```bash
# arduino-cli (or use the Arduino IDE if you prefer)
curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=$HOME/.local/bin sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json

# Python for the laptop logger
pip install -r logger/requirements.txt
```

Tested with the `esp32:esp32` core 3.3.x (ESP-IDF 5.5). On Linux, your user must be in the `dialout` group to open `/dev/ttyACM0`.

`CDCOnBoot=cdc` routes the serial port through the S3's native USB. **It is required on the ESP32-S3-Zero.**

```bash
FQBN="esp32:esp32:esp32s3:CDCOnBoot=cdc"
```

### 2. Step 1: listen only (`firmware/01_sniffer`)

```bash
cd firmware/01_sniffer
arduino-cli compile --fqbn $FQBN . && arduino-cli upload -p /dev/ttyACM0 --fqbn $FQBN .
arduino-cli monitor -p /dev/ttyACM0 -c baudrate=115200
```

Turn the ignition ON or start the engine. You should see hundreds of frames per second (`ms,ID,dlc,data`) and the LED **flashing green**.

- `frames=0` means the wiring is wrong.
- Many `bus_err` means your car may use 250 kbps. Change `TWAI_TIMING_CONFIG_500KBITS` to match.

### 3. Step 2: first question to the ECU (`firmware/02_probe`)

This firmware transmits, but it only asks for RPM (`01 0C`) and for the supported PID lists (`01 00/20/40/60`):

```
RPM=712.0  (raw 0B 20)
SUPPORTED 01-20: BF9FA893 -> 01 03 04 05 06 07 08 09 0C 0D 0E 0F 10 11 13 15 19 1C 1F 20
...
```

The LED turns green if the ECU answers and red if it doesn't. When there is no answer, the firmware prints a checklist of things to try.

**Save the supported-PID list.** It tells you which sensors your car exposes.

### 4. Step 3: the full logger (`firmware/03_logger`)

This firmware prints a continuous CSV stream, a few rows per second, with these columns:

```
ms,rpm,coolant_c,speed_kmh,load_pct,stft1,ltft1,stft2,ltft2,maf_gs,iat_c,tps_pct,volt_v,
o2_b1s1_lambda,o2_b2s1_lambda,o2_b1s2_v,timing_deg,o2_b2s2_v,cmd_lambda
```

When the ECU wakes up, and every 60 s after that, the firmware also prints diagnostic lines that start with `#`:

```
# PIDS supported: 01 03 04 05 ...
# MIL=off ecu_codes=0
# DTC 7E8: none
# PENDING 7E8: none
# MISFIRE cyl3 ewma=0 current=1
# VIN 7E8: ...
```

- PIDs your car doesn't support are left empty and never requested again, so they don't slow the loop down.
- On a 4-cylinder engine (a single bank), the bank 2 columns stay empty.
- If your car has narrowband O2 sensors (PID 0x14 instead of 0x24), see [`docs/READING_THE_DATA.md`](docs/READING_THE_DATA.md).

### 5. Laptop logger (`logger/obd_logger.py`)

```bash
cd logger
python3 obd_logger.py            # auto-detects the ESP32; or: python3 obd_logger.py /dev/ttyACM0
```

**Files it writes**, all in `sessions/`:

- `session_YYYYMMDD_HHMMSS.csv`, with a wall-clock timestamp on every row
- `latest.csv`, which always points to the current drive
- an `_alerts.log`

**Reconnects automatically:** unplug the cable or turn the car off, and the logger waits and picks up again.

**Alerts**, each with a terminal beep:

- coolant above 95 °C, or a fast rise once it is warm
- voltage under 13 V with the engine running
- LTFT outside ±10 %
- MIL on, any stored or pending code, or misfires

The thresholds are at the top of the file. **Privacy:** the VIN is masked on screen and in the log (`HIDE_VIN = True`).

---

## 🤖 The AI co-pilot

This project started with one person, a car, an ESP32 and Claude Code on a laptop. There are three ways to use an AI assistant with it:

1. **Build and adapt it to your car.** The build prompt explains the safety rules and walks through each step.
2. **Drive with a co-pilot.** The AI watches `sessions/latest.csv`, wakes up on its own when there is an alert, and also checks every few minutes. It sums up what matters, for example: "coolant steady at 86 °C, bank 1 trims +4 %, nothing unusual". You just drive.
3. **Analyse after the drive.** Ask something like "why does my LTFT rise under load?" and the AI compares drives.

The prompts are in **[`docs/AI_PROMPTS.md`](docs/AI_PROMPTS.md)**.

**[`docs/READING_THE_DATA.md`](docs/READING_THE_DATA.md)** explains the numbers: what a bank and LTFT are, normal ranges, and what common patterns mean.

---

## 📦 3D-printable case (`enclosure/`)

`enclosure_base.stl` and `enclosure_lid.stl` make a case with a footprint of about 50 × 56 mm, for the ESP32-S3-Zero and the SN65HVD230. It has:

- a USB-C opening
- a notch for the OBD wires, with a lid tab that clamps them
- zip-tie slots
- posts for M2 screws
- a thin skin over the LED so the light shows through

Print it in PETG or ASA, in a light colour, with no supports. PLA warps inside a car in the sun.

`enclosure.py` is parametric. Adjust the measurements to your modules and regenerate with:

```bash
blender -b --python enclosure/enclosure.py
```

![preview](enclosure/preview.png)

---

## 🧯 Troubleshooting

| Symptom | Likely cause |
|---|---|
| No serial output after flashing | `CDCOnBoot=cdc` is missing from the FQBN, or the sketch already finished: press RESET. |
| `frames=0` in the sniffer | CAN-H and CAN-L are swapped, there is no ground, the ignition is off, or the car doesn't use CAN on the OBD port (many pre-2008 cars). |
| High `bus_err` or `BUS_OFF` | Wrong bitrate (try 250k), loose wiring, or bad termination. |
| The sniffer sees frames but the probe gets no answer | Some cars have a gateway that only answers under certain conditions, or use 29-bit IDs. |
| `# ECU not responding` when the car is off | This is normal: the bus goes to sleep. It recovers on its own at the next start. |
| Empty columns | Your car doesn't support that PID. Check `# PIDS supported`. |

---

## Contributing

Tried it on another car? Open a [vehicle report](https://github.com/rault96/esp32-obd2-logger/issues/new?template=vehicle_report.yml) with:

- the make, model, year and engine
- the supported-PID list
- anything you had to change

That way the list grows for everyone. Before opening a PR, read [CONTRIBUTING.md](CONTRIBUTING.md): the read-only rule is not negotiable.

## License

MIT, see [LICENSE](LICENSE). **No warranty: you are responsible for what you connect to your car.**

Built by a 2007 FJ Cruiser owner, with Claude (Anthropic) as coding and diagnostics co-pilot.
