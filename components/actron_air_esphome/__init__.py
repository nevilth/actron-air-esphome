"""Actron Air ESPHome component.

Decodes the pulse train from an Actron Air keypad display to extract
temperature setpoint, mode indicators, fan speeds, and zone states.
"""

from typing import Any

from esphome import pins
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PIN

CODEOWNERS = ["@nevilth"]
AUTO_LOAD = ["sensor", "binary_sensor", "text_sensor"]

# Shared constant for referencing the parent component
CONF_ACTRON_AIR_ESPHOME_ID = "actron_air_esphome_id"

actron_air_esphome_ns = cg.esphome_ns.namespace("actron_air_esphome")
ActronAirKeypad = actron_air_esphome_ns.class_("ActronAirKeypad", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ActronAirKeypad),
        # An interrupt is attached to this pin, so it must be a pin on the ESP
        # itself. Pins on an I/O expander are rejected at validation time.
        cv.Required(CONF_PIN): pins.internal_gpio_input_pin_schema,
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config: dict[str, Any]) -> None:
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    pin = await cg.gpio_pin_expression(config[CONF_PIN])
    cg.add(var.set_pin(pin))
