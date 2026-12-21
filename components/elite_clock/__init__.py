"""CYD-Elite: tumbling Elite ships + clock, drawn on any ESPHome display."""

from pathlib import Path

import esphome.codegen as cg
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.components import time
from esphome.const import CONF_ID, CONF_TIME_ID

CODEOWNERS = ["@DJL-F3D"]
DEPENDENCIES = ["display"]

elite_clock_ns = cg.esphome_ns.namespace("elite_clock")
EliteClock = elite_clock_ns.class_("EliteClock", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(EliteClock),
        cv.Optional(CONF_TIME_ID): cv.use_id(time.RealTimeClock),
        cv.Optional("fallback_time_id"): cv.use_id(time.RealTimeClock),
        # restyle the device's own web page (web_server v3) as a space console
        cv.Optional("web_theme", default=True): cv.boolean,
    }
).extend(cv.COMPONENT_SCHEMA)

WEB_THEME_JS = Path(__file__).parent / "web" / "elite-theme.js"


def _final_validate(config):
    # Hand our theme script to web_server as its js_include. The path is absolute, so it works
    # wherever the device config lives (adopted configs pull this component from GitHub).
    if not config.get("web_theme", True):
        return
    web = fv.full_config.get().get("web_server")
    if web is None or web.get("version") != 3 or "js_include" in web:
        return
    web["js_include"] = WEB_THEME_JS


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    if CONF_TIME_ID in config:
        t = await cg.get_variable(config[CONF_TIME_ID])
        cg.add(var.set_time(t))
    if "fallback_time_id" in config:
        t = await cg.get_variable(config["fallback_time_id"])
        cg.add(var.set_fallback_time(t))
