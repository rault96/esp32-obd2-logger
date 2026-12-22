# Contributing

Thanks for helping! Reports from other vehicles are the most valuable contribution: they show which cars this works on and what needs adapting.

## The one hard rule: read-only

This project must never be able to change anything in a car. Pull requests will be **rejected** if they:

- add any OBD/UDS service outside the whitelist `0x01, 0x03, 0x06, 0x07, 0x09`
  (e.g. `0x04` clear codes, `0x08` control, `0x10` sessions, `0x27` security access,
  `0x2E` write, `0x2F`/`0x31` actuator tests/routines, `0x34`+ download/reprogramming);
- transmit anything that bypasses `obdSendRaw()` / `obdSend()` (the only exception is the ISO-TP flow-control frame);
- remove or weaken the whitelist check, even behind a flag.

Manufacturer-specific *read* services (e.g. Toyota `0x21`/`0x22`) are out of scope for now; open an issue to discuss first.

## Ways to help

- **Vehicle report:** use the "Vehicle report" issue template with your make/model/year/engine and the `SUPPORTED` lines from `02_probe`.
- **Bug report:** use the "Bug report" template and include the serial output.
- **Pull requests:** keep them small and focused. Say which car and board you tested on, and paste the serial output that shows it working.
- **Questions** ("will this work on my car?"): use [Discussions](https://github.com/rault96/esp32-obd2-logger/discussions).

## Privacy

Never paste your full VIN, or CSVs that show where and when you drive. Mask the last 8 characters of the VIN (`JTEXXXXXX********`).
