# Prompts for using this project with an AI assistant

These prompts work best with an assistant that **can run commands on your computer**, such as Claude Code. That kind of assistant can compile, flash, read the serial port and check the CSV by itself. A regular chat works too, but then you copy and paste the output yourself.

Copy a block and replace everything in `<...>`.

---

## 1. Build prompt: adapt the project to your car

```text
Project: OBD-II telemetry for my <YEAR MAKE MODEL (ENGINE)>, <automatic/manual> transmission.
Hardware: Waveshare ESP32-S3-Zero + SN65HVD230 transceiver. CTX->GPIO4, CRX->GPIO5,
WS2812 LED on GPIO21. OBD pin 6 = CAN-H, pin 14 = CAN-L, pins 4/5 = GND, pin 16 insulated.
The ESP32 is powered over USB from my laptop. I'm using this repo: <path or URL>.

SAFETY RULES (mandatory, not negotiable):
- Read-only. Whitelist of OBD services: 0x01, 0x03, 0x06, 0x07, 0x09.
  Block everything else in a single transmit function (0x04 clear codes, 0x08,
  UDS 0x10/0x27/0x2E/0x2F/0x31/0x34..., any kind of write).
- Never reprogram the ECU or write to any module.
- Start with TWAI in LISTEN_ONLY (firmware 01_sniffer) before transmitting anything.
- If an improvement needs a service outside the whitelist, do NOT do it: explain
  the risk to me and ask first.

What I need, step by step, checking each step against the real serial output:
a) Flash 01_sniffer and confirm there is traffic at 500 kbps (if not, try 250 kbps).
b) Flash 02_probe: RPM with 0x7DF 02 01 0C and the answer on 0x7E8-0x7EF. If there is
   no answer, walk me through it with a multimeter (60 ohm between pins 6 and 14 with
   the ignition off, ground, CAN-H/L not swapped).
c) Save the supported-PID list for MY car and explain it to me.
d) Adapt 03_logger to my PIDs (4-cylinder = a single bank; narrowband vs. wideband O2,
   etc.) and run logger/obd_logger.py.
e) Tune the logger's alert thresholds to the normal values for my engine.

Explain what every value means in plain language. I'm not a mechanic.
```

---

## 2. Co-pilot prompt: while you drive

> **Safety:** you drive and the AI watches. Don't read the screen while moving. If your AI app supports voice notes or reading answers aloud, use them, and only while you are stopped.

```text
I'm about to drive. The logger is already running (logger/obd_logger.py), writing to
logger/sessions/latest.csv; its console output goes to logger/logger.out.

While I drive:
- Watch logger.out and wake up on your own whenever an "ALERT" line appears, and
  also every ~5 minutes for a check-in.
  (In Claude Code: use the Monitor tool on logger.out, e.g.
   tail -F logger.out | grep --line-buffered ALERT, plus a 5-minute timer.)
- At each check-in, read only the new rows of latest.csv and tell me in 2-3 sentences:
  coolant temperature and trend, voltage, fuel trims for both banks (idle vs. load),
  and anything out of the ordinary.
- If something is urgent (overheating, falling voltage, MIL on, misfires), say it
  first and clearly, with what to do: pull over, turn off the A/C, etc.
- Keep messages short: I'll only read or listen to them when I'm stopped.
- Do NOT send ANY request to the ECU outside the whitelist (01/03/06/07/09).
- When I tell you I've parked, stop watching and give me a summary of the drive.

What I already know about my car: <e.g. coolant normally 84-87 C, idle LTFT +3 %,
+10 % under load, idle ~700 rpm>.
What I want to look at today: <e.g. whether the trims changed after cleaning the MAF>.
```

---

## 3. Analysis prompt: after the drive

```text
logger/sessions/ has my drives (CSV files with a timestamp column). Compare
<session_A.csv> against <session_B.csv>:
- Total fuel trim (STFT+LTFT) per bank, split into warm idle (rpm<900, speed 0,
  coolant>80) and high load (load_pct>60).
- Actual lambda (o2_b*_lambda) vs. commanded lambda (cmd_lambda) under hard acceleration.
- Coolant warm-up curve and steady-state temperature.
- Voltage at idle, cruising and while cranking.
- Misfires and any codes in the *_alerts.log files.
Give me conclusions in plain language, how confident you are in each one, and which
cheap or shop test would confirm the main suspicion.
Do not make up data that isn't in the CSVs.
```

---

## Lessons learned

- **Make the AI verify with data instead of assuming.** In one case a wrong PID (0x34 instead of 0x28) meant "bank 2" was really a copy of bank 1. It was caught because the two columns were identical in all 6,956 rows. Ask the AI to look for columns that are suspiciously identical.
- **Set thresholds with context.** If your car normally sits at +10 % LTFT under load, an alert at ±10 % is only noise. Learn your baseline first, then tune.
- **Stop processes carefully.** Have the AI kill the logger by its exact PID. A `pkill -f obd_logger` can also kill the shell it was launched from.
- **Your VIN and your routes are personal data.** Don't upload your CSVs. This repo's `.gitignore` already excludes them.
