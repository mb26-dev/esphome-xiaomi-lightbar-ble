# SPDX-License-Identifier: GPL-3.0-or-later
import esphome.codegen as cg
from esphome.components import light
import esphome.config_validation as cv
from esphome.const import CONF_DEFAULT_TRANSITION_LENGTH, CONF_OUTPUT_ID

from . import LightbarHub, ns

CONF_HUB_ID = "xiaomi_lightbar_ble_id"
LightbarLight = ns.class_("LightbarLight", light.LightOutput, cg.Component)

CONFIG_SCHEMA = light.RGB_LIGHT_SCHEMA.extend(
    {
        cv.GenerateID(CONF_OUTPUT_ID): cv.declare_id(LightbarLight),
        cv.GenerateID(CONF_HUB_ID): cv.use_id(LightbarHub),
        # The lamp moves in 16 steps and every step needs a radio command, so no fading.
        cv.Optional(
            CONF_DEFAULT_TRANSITION_LENGTH, default="0s"
        ): cv.positive_time_period_milliseconds,
    }
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await cg.register_component(var, {})
    await light.register_light(var, config)
    hub = await cg.get_variable(config[CONF_HUB_ID])
    cg.add(var.set_hub(hub))
