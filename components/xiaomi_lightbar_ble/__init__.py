# SPDX-License-Identifier: GPL-3.0-or-later
"""Xiaomi MJGJD01YL light bar remote over BLE 5 extended advertising. Wi-Fi stays connected."""

import re

import esphome.codegen as cg
from esphome.components import esp32
import esphome.config_validation as cv
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32", "wifi"]
CONFLICTS_WITH = ["esp32_ble", "esp32_ble_tracker", "esp32_ble_beacon"]

CONF_REMOTE_ID = "remote_id"
CONF_SEND_TIME = "send_time"

ns = cg.esphome_ns.namespace("xiaomi_lightbar_ble")
LightbarHub = ns.class_("LightbarHub", cg.Component)


def remote_id(value):
    value = cv.string_strict(value)
    if not re.fullmatch(r"[0-9a-fA-F]{6}", value):
        raise cv.Invalid("remote_id must be six hex digits in quotes")
    return value


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(LightbarHub),
            cv.Required(CONF_REMOTE_ID): remote_id,
            cv.Optional(CONF_SEND_TIME, default="240ms"): cv.All(
                cv.positive_time_period_milliseconds,
                cv.Range(min=cv.TimePeriod(milliseconds=40)),
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
    esp32.only_on_variant(supported=[esp32.VARIANT_ESP32S3]),
)


async def to_code(config):
    esp32.request_bluetooth()
    esp32.request_software_coexistence()
    esp32.add_idf_sdkconfig_option("CONFIG_BT_CONTROLLER_ONLY", True)
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_remote_id(int(config[CONF_REMOTE_ID], 16)))
    cg.add(var.set_send_time(config[CONF_SEND_TIME].total_milliseconds))
