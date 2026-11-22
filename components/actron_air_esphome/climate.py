"""Climate platform for the Actron Air ESPHome component.

Part of the actron_air_esphome component, which started as
johnf/actron-air-esphome (MIT licence, Copyright (c) 2025 John Ferlito; see
LICENSE in this folder). New for the climate entity (design brief
docs/briefs/2026-11-19-actron-climate-firmware/brief.md, 4.1 and 4.2).

The entity presses buttons only through ``on_press``, which the YAML sends to
the queued ``press`` script, and waits for that script with ``queue_busy``.
"""

from typing import Any

from esphome import automation
import esphome.codegen as cg
from esphome.components import binary_sensor, climate, number, sensor, text_sensor
import esphome.config_validation as cv
from esphome.const import CONF_TRIGGER_ID

from . import CONF_ACTRON_AIR_ESPHOME_ID, ActronAirKeypad, actron_air_esphome_ns

DEPENDENCIES = ["actron_air_esphome"]
AUTO_LOAD = ["binary_sensor", "number", "sensor", "text_sensor"]

CONF_QUEUE_BUSY = "queue_busy"
CONF_ON_PRESS = "on_press"
CONF_RUNNING = "running"
CONF_CURRENT_TEMPERATURE = "current_temperature"
CONF_LAST_COMMAND = "last_command"
CONF_SETTLE_TIME = "settle_time"
CONF_LIGHT_WAIT = "light_wait"
CONF_MAX_MODE_PRESSES = "max_mode_presses"
CONF_FAN_WAIT = "fan_wait"

ActronAirClimate = actron_air_esphome_ns.class_(
    "ActronAirClimate", climate.Climate, cg.Component
)
ActronAirClimatePressTrigger = actron_air_esphome_ns.class_(
    "ActronAirClimatePressTrigger", automation.Trigger.template(cg.int_, cg.int_)
)

CONFIG_SCHEMA = (
    climate.climate_schema(ActronAirClimate)
    .extend(
        {
            cv.GenerateID(CONF_ACTRON_AIR_ESPHOME_ID): cv.use_id(ActronAirKeypad),
            # True while the press script is running (or has presses queued).
            cv.Required(CONF_QUEUE_BUSY): cv.returning_lambda,
            # Gets x = button index (0 power, 1 mode, 2 fan, 3 temp up,
            # 4 temp down) and want (-1 always, 1 only if off, 0 only if on).
            cv.Required(CONF_ON_PRESS): automation.validate_automation(
                {
                    cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(
                        ActronAirClimatePressTrigger
                    ),
                }
            ),
            cv.Optional(CONF_RUNNING): cv.use_id(binary_sensor.BinarySensor),
            cv.Optional(CONF_CURRENT_TEMPERATURE): cv.use_id(sensor.Sensor),
            cv.Optional(CONF_LAST_COMMAND): text_sensor.text_sensor_schema(
                icon="mdi:console-line"
            ),
            cv.Optional(CONF_SETTLE_TIME): cv.use_id(number.Number),
            cv.Optional(CONF_LIGHT_WAIT): cv.use_id(number.Number),
            cv.Optional(CONF_MAX_MODE_PRESSES): cv.use_id(number.Number),
            cv.Optional(CONF_FAN_WAIT): cv.use_id(number.Number),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config: dict[str, Any]) -> None:
    var = await climate.new_climate(config)
    await cg.register_component(var, config)

    parent = await cg.get_variable(config[CONF_ACTRON_AIR_ESPHOME_ID])
    cg.add(var.set_keypad(parent))

    busy = await cg.process_lambda(config[CONF_QUEUE_BUSY], [], return_type=cg.bool_)
    cg.add(var.set_queue_busy(busy))

    for conf in config[CONF_ON_PRESS]:
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(
            trigger, [(cg.int_, "x"), (cg.int_, "want")], conf
        )

    if CONF_RUNNING in config:
        cg.add(var.set_running_sensor(await cg.get_variable(config[CONF_RUNNING])))
    if CONF_CURRENT_TEMPERATURE in config:
        cg.add(
            var.set_current_temperature_sensor(
                await cg.get_variable(config[CONF_CURRENT_TEMPERATURE])
            )
        )
    if CONF_LAST_COMMAND in config:
        ts = await text_sensor.new_text_sensor(config[CONF_LAST_COMMAND])
        cg.add(var.set_last_command_sensor(ts))
    if CONF_SETTLE_TIME in config:
        cg.add(var.set_settle_time_number(await cg.get_variable(config[CONF_SETTLE_TIME])))
    if CONF_LIGHT_WAIT in config:
        cg.add(var.set_light_wait_number(await cg.get_variable(config[CONF_LIGHT_WAIT])))
    if CONF_MAX_MODE_PRESSES in config:
        cg.add(
            var.set_max_mode_presses_number(
                await cg.get_variable(config[CONF_MAX_MODE_PRESSES])
            )
        )
    if CONF_FAN_WAIT in config:
        cg.add(var.set_fan_wait_number(await cg.get_variable(config[CONF_FAN_WAIT])))
