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
- `failed: <why> (<n> presses, <s> s)` when it gave up;
- `cancelled: manual <button> press (keypad|HA) - wanted <target>` when a
  person changed something during the request (below).

## Fan mode after a restart (7 Dec 2026)

HA shows a climate with no fan mode as `on`, which is not one of this
entity's modes. The fan mode last read from the lights is therefore kept in
flash (ESPHome's saved climate state) and shown after a restart, until a fan
light is read. Only the fan is restored; mode and setpoint always come from
the lights. The first start after installing this shows `on` once more.

## Manual changes cancel a request (7 Dec 2026)

The person wins: while a climate request is active, a change the firmware
did not cause cancels it. The firmware stops pressing, clears the target
(nothing is saved for the next start) and the next climate request starts
fresh. A press of ours already in the queue still runs.

- **From HA (`HA`):** a Power, Mode, Fan, Temp Up, Temp Down, Timer, Timer Up
  or Timer Down press that did not come from the climate entity, as it
  enters the `press` script (even if the script then skips it). Zone presses
  do not cancel. These buttons and the Power switch are `internal` since
  7 Dec 2026, so only firmware code could send one now.
- **From the wall keypad (`keypad`):** every 100 ms the lights (mode, fan
  speed, shown setpoint) are compared with the last ones. A change is
  explained if one of the firmware's own presses is still in flight or
  settling (until the queue has been idle for 2 x settle time, plus the light
  wait after Power or Fan from off) and could cause it: Power on explains
  the unit coming on (mode and fan lights) but not going off, Power off the
  reverse, Mode a mode change between running modes and a fan change, Fan
  only a fan change, Temp Up / Down only a setpoint move their own way. Only
  Temp Up / Down explain a setpoint move: the unit keeps the setpoint over
  Power and shares it across modes (seen 22 Nov and 7 Dec 2026; a wall Temp
  Down 3 s after our power-on was missed until this was tightened). An
  unexplained change that lasts 1 s cancels; nothing is pressed meanwhile.
  `<button>` is the likely button for the part no press of ours explains
  (Power, Mode, Fan, Temp Up, Temp Down) or `change`.
- **Not manual:** a press the unit ignored (no change: retried within the
  limits), "E5P", the start sequence, fan lights coming and going (start
  sequence, no demand), the display switching away from the setpoint, a
  frame with two mode lights.

A wall press that happens to match the press in flight (for example Temp Up
while the firmware presses Temp Up) is not detected; the request then goes
on to its target.

At boot (4 Dec 2026), before any request, it shows
`ready: restarted (<reason>)`, so HA never shows "unknown" after a restart.
The reason comes from the ESP32's reset reason: `power-on`, `brownout`,
`software` (an OTA install or a restart from HA), `panic`, `watchdog`,
`external`, `deep sleep`, or `unknown reason`. The same reason is logged at
INFO by `dump_config`. Nothing is pressed at boot.

Unit tests: `tests/run-actron-tests.sh` from the esphome repo root.
