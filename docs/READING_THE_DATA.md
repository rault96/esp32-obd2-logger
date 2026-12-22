# Reading the data

These are general guidelines for a warm, healthy gasoline engine. Your engine's own normal values matter more than any table. Log a few drives first to learn your baseline, then watch for **changes** from it.

## Columns

| Column | PID | Unit | Formula | Typical warm values |
|---|---|---|---|---|
| `rpm` | 0x0C | rpm | (A·256+B)/4 | Idle 600–850 |
| `coolant_c` | 0x05 | °C | A−40 | 85–100 once warm, stable |
| `speed_kmh` | 0x0D | km/h | A | |
| `load_pct` | 0x04 | % | A·100/255 | Idle 15–35, cruise 20–50, WOT 80–100 |
| `stft1`, `stft2` | 0x06, 0x08 | % | (A−128)·100/128 | Moves quickly around 0, ±10 |
| `ltft1`, `ltft2` | 0x07, 0x09 | % | (A−128)·100/128 | Within ±5 is great; ±10 is worth watching |
| `maf_gs` | 0x10 | g/s | (A·256+B)/100 | Idle ≈ engine litres × 1.5–2 (a 4.0 L engine at idle: ~5–7 g/s) |
| `iat_c` | 0x0F | °C | A−40 | Ambient to ambient +20 |
| `tps_pct` | 0x11 | % | A·100/255 | |
| `volt_v` | 0x42 | V | (A·256+B)/1000 | 13.5–14.7 charging; some Toyotas idle near 13 |
| `o2_b1s1_lambda`, `o2_b2s1_lambda` | 0x24, 0x28 | λ | (A·256+B)·2/65536 | ~1.00 at cruise; >1 on decel fuel cut |
| `o2_b1s2_v`, `o2_b2s2_v` | 0x15, 0x19 | V | A/200 | Fairly steady 0.6–0.8 with a good catalyst |
| `timing_deg` | 0x0E | ° BTDC | A/2−64 | |
| `cmd_lambda` | 0x44 | λ | (A·256+B)·2/65536 | 1.00 normally; <1 (richer) at full throttle |

> **Careful with O2 PIDs.** 0x24–0x2B are wideband (lambda) sensors numbered in PID 0x13 order. 0x34–0x3B are the *current* variant of the **same** sensors, so 0x34 is bank 1 sensor 1 again, not bank 2. If your car uses narrowband upstream sensors, use 0x14/0x18 instead (voltage A/200 that switches between 0.1 and 0.9 V).

## Key concepts

- **Bank:** on a V engine (V6, V8), each cylinder row has its own exhaust and its own upstream O2 sensor. Bank 1 is the side with cylinder 1. A 4-cylinder inline engine has only bank 1.
- **Sensor 1 / sensor 2:** sensor 1 is before the catalytic converter and controls the fuel mixture. Sensor 2 is after the converter and checks that the converter works.
- **STFT (short-term fuel trim):** the ECU's instant correction to the fuel mixture. It moves constantly.
- **LTFT (long-term fuel trim):** the correction the ECU has *learned*. A positive value means the ECU is adding fuel because the engine runs lean: more air than expected, or less fuel than expected. A negative value means it is removing fuel.
- **Total trim** = STFT + LTFT. Compare totals, not just LTFT.

## Patterns and what they usually mean

| Pattern | Usual suspects |
|---|---|
| Positive trims mainly **at idle**, close to 0 under load | Vacuum leak: hoses, intake gasket, PCV |
| Positive trims mainly **under load**, close to 0 at idle | Fuel delivery: weak pump, clogged filter, pressure regulator. Also a dirty or aging MAF. |
| Positive trims everywhere, the same on both banks | MAF reading low, or fuel pressure low |
| Only **one bank** off | Something on that side: injector, exhaust leak before the O2 sensor, intake leak near those cylinders |
| Negative trims | Leaking injector, fuel pressure too high, a MAF reading high, or a fuel-contaminated oil smell |
| Coolant **oscillates** or climbs at cruise | Thermostat, low coolant, fan, or air in the system after a refill |
| Voltage under ~13 V at cruise | Alternator or belt. Test the battery too. |
| Cranking voltage dips under ~9.5 V | The battery is getting weak |
| Sensor 2 copies sensor 1's switching | The catalytic converter is losing efficiency |
| `MISFIRE cylN current=` keeps growing | Spark plug, coil or injector on that cylinder. A few counts on a cold start are common. |

## Example: our baseline (2007 FJ Cruiser, 4.0 L 1GR-FE, automatic)

| Condition | Value |
|---|---|
| Idle | ~700 rpm in park, idle-up to ~800 with the A/C on |
| Coolant | 84–87 °C, very stable |
| MAF at idle | ~5–6 g/s |
| Voltage | 12.9–13.0 V at idle in drive (normal for this car); 9.06 V minimum while cranking |
| LTFT at idle | +1 to +6 % |
| Total trim under high load (>60 %) | +9 to +11 % on **both** banks. Cleaning the MAF did not change it, so fuel pressure is the next thing to test. |
| Misfires | 1–2 counts on cold starts only; long-term average 0 |

This is the kind of comparison the AI prompts in [AI_PROMPTS.md](AI_PROMPTS.md) are built for.

## What OBD can't tell you

OBD can't see:

- coolant **level** (only temperature)
- A/C refrigerant charge
- power steering fluid
- tyre balance or alignment
- most 4x4 status

Some of these show up as private messages on the CAN bus. You can study them with `01_sniffer` (listen-only), but they are manufacturer-specific and outside the OBD standard.
