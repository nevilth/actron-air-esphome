# actron_air_esphome

ESPHome component that emulates the wall keypad of an Actron Air ducted
system: it reads the keypad display line (mode, fan and zone lights, the
7-segment setpoint) and presses the keypad buttons.

## History and credit

- **John Ferlito** wrote the original component and package
  (johnf/actron-air-esphome, MIT licence, see `LICENSE`), and was the
  inspiration for this one. His hardware drove the keypad line from a DAC
  through a transistor to produce the voltage levels the Actron unit detects.
- **Nevil** forked it (nevilth/actron-air-esphome; this folder in the esphome
  repo is now the master copy). With the 8-zone controller the voltage steps
  between zones are small, and the transistor drifted as it warmed up, which
  made the DAC design unreliable here. The hardware was rebuilt around a
  resistor ladder like the original keypad's, with opto-couplers in place of
  the physical switches (MCP23017 outputs). Since the fork, the interrupt
  handler was rewritten and decoding of the inside-temperature display was
  added. The YAML package is based on John's, adapted to that hardware.
- **Climate entity** (Nov 2026): `actron_climate_logic.*` (pure C++ command
  logic, unit-tested in `tests/actron_climate/`) and `actron_air_climate.*` /
  `climate.py` (ESPHome glue). It presses a button, re-reads the lights, and
  repeats up to a limit, then reports in "Last Command". Design:
  `docs/briefs/2026-11-19-actron-climate-firmware/brief.md` in the
  claude-workspace repo.

## Files

| File | What |
|---|---|
| `actron_air_keypad.*`, `__init__.py`, `sensor.py`, `binary_sensor.py`, `text_sensor.py` | Display decoding and its sensors |
| `actron_climate_logic.*` | Climate command logic, no ESPHome headers |
| `actron_air_climate.*`, `climate.py` | Climate platform |
| `LICENSE` | John Ferlito's MIT licence |

## Last Command

The `last_command` text sensor of the climate platform shows the latest
climate request and its outcome:

- `busy: <target>` while a request is being worked on;
- `ok: <mode> ... (<n> presses, <s> s)` when the lights show the target,
  with any setpoint or fan saved for the next start;
- `failed: <why> (<n> presses, <s> s)` when it gave up.

At boot (4 Dec 2026), before any request, it shows
`ready: restarted (<reason>)`, so HA never shows "unknown" after a restart.
The reason comes from the ESP32's reset reason: `power-on`, `brownout`,
`software` (an OTA install or a restart from HA), `panic`, `watchdog`,
`external`, `deep sleep`, or `unknown reason`. The same reason is logged at
INFO by `dump_config`. Nothing is pressed at boot.

Unit tests: `tests/run-actron-tests.sh` from the esphome repo root.
